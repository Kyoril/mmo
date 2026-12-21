// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/shard_service.h"

#include <algorithm>

using namespace mmo;

namespace
{
	constexpr MapId Alestia = 0;
	constexpr MapId Crypt = 1;
	constexpr NodeId NodeA = 1;
	constexpr NodeId NodeB = 2;
	constexpr GameTime Second = constants::OneSecond;
	constexpr GameTime Minute = constants::OneMinute;

	struct RecordingLink final : IShardNodeLink
	{
		struct Order
		{
			NodeId node;
			InstanceId id;
			MapId mapId;
		};

		std::vector<Order> requested;
		std::vector<InstanceId> closed;

		void RequestShard(const NodeId node, const InstanceId id, const MapId mapId) override { requested.push_back({ node, id, mapId }); }
		void CloseShard(NodeId, const InstanceId id) override { closed.push_back(id); }
		void RequestMove(NodeId, uint64, InstanceId) override {}
		void CancelMove(NodeId, uint64) override {}
	};

	/// Limits that fill up quickly: two shards of two players, the second one opens after one player.
	ShardLimits TinyLimits()
	{
		ShardLimits limits;
		limits.maxShardsPerMap = 2;
		limits.softLimit = 1;
		limits.hardLimit = 2;
		return limits;
	}

	ShardLimits Limits(const uint32 maxShardsPerMap)
	{
		ShardLimits limits;
		limits.maxShardsPerMap = maxShardsPerMap;
		return limits;
	}

	struct ServiceFixture
	{
		GameTime now = 1000 * Minute;
		RecordingLink link;
		std::unique_ptr<ShardService> service;
		std::vector<uint64> ready;
		std::vector<std::pair<uint64, uint32>> positions;
		std::map<uint64, LoginResult> logins;

		void Create(const ShardLimits& limits, const uint32 capacity = 10000)
		{
			service = std::make_unique<ShardService>(limits, link,
				[](uint64, uint64) { return SocialRelation::None; }, [this]() { return now; });
			service->queuePlaceReady.connect([this](const uint64 guid) { ready.push_back(guid); });
			service->queuePositionChanged.connect([this](const uint64 guid, const uint32 position) { positions.emplace_back(guid, position); });
			service->OnNodeChanged(NodeA, { Alestia, Crypt }, capacity);
		}

		static PlacementRequest Request(const uint64 guid, const MapId mapId = Alestia)
		{
			PlacementRequest request{};
			request.characterGuid = guid;
			request.mapId = mapId;
			request.locale = LocaleIndex::deDE;
			return request;
		}

		void Login(const PlacementRequest& request)
		{
			logins.erase(request.characterGuid);
			service->PlaceAtLogin(request, [this, guid = request.characterGuid](const LoginResult& result)
			{
				REQUIRE_FALSE(logins.contains(guid));
				logins.emplace(guid, result);
			});
		}

		void Login(const uint64 guid)
		{
			Login(Request(guid));
		}

		/// Confirms every order that is still open.
		void OpenAll()
		{
			for (size_t i = 0; i < link.requested.size(); ++i)
			{
				service->OnShardOpened(link.requested[i].id);
			}
		}

		bool Has(const uint64 guid) const
		{
			return logins.contains(guid);
		}

		InstanceId ShardOf(const uint64 guid) const
		{
			REQUIRE(logins.contains(guid));
			REQUIRE(std::holds_alternative<Placement>(logins.at(guid)));
			return std::get<Placement>(logins.at(guid)).shard;
		}

		bool IsIn(const uint64 guid) const
		{
			return logins.contains(guid) && std::holds_alternative<Placement>(logins.at(guid));
		}

		/// 0 if not queued.
		uint32 QueuedAt(const uint64 guid) const
		{
			const auto it = logins.find(guid);
			const auto* queued = it != logins.end() ? std::get_if<Queued>(&it->second) : nullptr;
			return queued ? queued->position : 0;
		}

		/// Four players in a world of tiny limits, which is full then.
		void FillWorld()
		{
			Create(TinyLimits());
			for (uint64 guid = 1; guid <= 4; ++guid)
			{
				Login(guid);
			}
			OpenAll();
			for (uint64 guid = 1; guid <= 4; ++guid)
			{
				REQUIRE(IsIn(guid));
			}
			REQUIRE(link.requested.size() == 2);
		}
	};
}

TEST_CASE_METHOD(ServiceFixture, "The first login orders a shard and waits for it", "[shard_service]")
{
	Create(Limits(3));
	Login(1);
	REQUIRE(link.requested.size() == 1);
	CHECK(link.requested[0].node == NodeA);
	CHECK(link.requested[0].mapId == Alestia);
	CHECK_FALSE(Has(1));

	// Their friends do not open another one.
	for (uint64 guid = 2; guid <= 5; ++guid)
	{
		PlacementRequest request = Request(guid);
		request.groupLeader = 1;
		request.groupMembers = { 1, 2, 3, 4, 5 };
		Login(request);
	}
	CHECK(link.requested.size() == 1);

	service->OnShardOpened(link.requested[0].id);
	for (uint64 guid = 1; guid <= 5; ++guid)
	{
		CHECK(ShardOf(guid) == link.requested[0].id);
		CHECK(std::get<Placement>(logins.at(guid)).node == NodeA);
	}
}

TEST_CASE_METHOD(ServiceFixture, "Nobody gets in without a node for the map", "[shard_service]")
{
	Create(Limits(3));
	Login(Request(1, 77));
	REQUIRE(Has(1));
	CHECK(std::holds_alternative<NoNode>(logins.at(1)));

	bool called = false;
	service->PlaceInGame(Request(2, 77), [&](const std::optional<Placement>& placement)
	{
		called = true;
		CHECK_FALSE(placement.has_value());
	});
	CHECK(called);
}

TEST_CASE_METHOD(ServiceFixture, "A shard that cannot be created is ordered once more", "[shard_service]")
{
	Create(Limits(3));
	Login(1);
	uint32 inGameAnswers = 0;
	std::optional<Placement> inGame;
	service->PlaceInGame(Request(2), [&](const std::optional<Placement>& placement)
	{
		++inGameAnswers;
		inGame = placement;
	});

	service->OnShardFailed(link.requested[0].id);
	REQUIRE(link.requested.size() == 2);
	CHECK_FALSE(Has(1));
	CHECK(inGameAnswers == 0);

	SECTION("and then it works")
	{
		service->OnShardOpened(link.requested[1].id);
		CHECK(ShardOf(1) == link.requested[1].id);
		REQUIRE(inGame.has_value());
		CHECK(inGame->shard == link.requested[1].id);
	}
	SECTION("a second failure is final")
	{
		service->OnShardFailed(link.requested[1].id);
		CHECK(link.requested.size() == 2);
		REQUIRE(Has(1));
		CHECK(std::holds_alternative<NoNode>(logins.at(1)));
		CHECK(inGameAnswers == 1);
		CHECK_FALSE(inGame.has_value());
		CHECK(service->GetDirectory().List().empty());
	}
}

TEST_CASE_METHOD(ServiceFixture, "Losing the node while players wait assigns them to another one", "[shard_service]")
{
	Create(Limits(3));
	Login(1);
	service->OnNodeChanged(NodeB, { Alestia }, 10000);
	service->OnNodeLost(NodeA);
	REQUIRE(link.requested.size() == 2);
	CHECK(link.requested[1].node == NodeB);
	service->OnShardOpened(link.requested[1].id);
	CHECK(ShardOf(1) == link.requested[1].id);
}

TEST_CASE_METHOD(ServiceFixture, "A player who gives up while waiting is not answered", "[shard_service]")
{
	Create(Limits(3));
	Login(1);
	service->OnLeft(1, false);
	OpenAll();
	CHECK_FALSE(Has(1));
	CHECK(service->GetDirectory().GetShardOf(1).is_nil());
}

TEST_CASE_METHOD(ServiceFixture, "A full world queues logins but nobody who is in the game", "[shard_service]")
{
	FillWorld();
	Login(5);
	CHECK(QueuedAt(5) == 1);
	Login(6);
	CHECK(QueuedAt(6) == 2);
	CHECK(service->GetQueueLength(Alestia) == 2);

	bool placed = false;
	service->PlaceInGame(Request(7), [&](const std::optional<Placement>& placement) { placed = placement.has_value(); });
	CHECK(placed);
	CHECK(link.requested.size() == 2);
}

TEST_CASE_METHOD(ServiceFixture, "A free place is held for the first in the queue", "[shard_service]")
{
	FillWorld();
	const InstanceId freed = ShardOf(3);
	Login(5);
	Login(6);

	service->OnLeft(3, false);
	CHECK(ready == std::vector<uint64>{ 5 });

	// Somebody faster does not get it.
	Login(7);
	CHECK(QueuedAt(7) == 2);

	Login(5);
	CHECK(ShardOf(5) == freed);
	CHECK(ready.size() == 1);
}

TEST_CASE_METHOD(ServiceFixture, "A place that is not used goes to the next one", "[shard_service]")
{
	FillWorld();
	Login(5);
	Login(6);
	service->OnLeft(3, false);
	REQUIRE(ready == std::vector<uint64>{ 5 });

	SECTION("after a minute")
	{
		now += 60 * Second - 1;
		service->Update();
		CHECK(ready.size() == 1);
		now += 1;
		service->Update();
		CHECK(ready == std::vector<uint64>{ 5, 6 });
	}
	SECTION("when the player cancels")
	{
		service->CancelQueue(5);
		CHECK(ready == std::vector<uint64>{ 5, 6 });
	}
}

TEST_CASE_METHOD(ServiceFixture, "Cancelling while waiting moves the others up", "[shard_service]")
{
	FillWorld();
	Login(5);
	Login(6);
	Login(7);
	service->CancelQueue(5);
	service->Update();
	CHECK(positions == std::vector<std::pair<uint64, uint32>>{ { 6, 1 }, { 7, 2 } });

	// Not more often than every three seconds.
	service->CancelQueue(6);
	now += 3 * Second - 1;
	service->Update();
	CHECK(positions.size() == 2);
	now += 1;
	service->Update();
	REQUIRE(positions.size() == 3);
	CHECK(positions[2] == std::pair<uint64, uint32>{ 7, 1 });
}

TEST_CASE_METHOD(ServiceFixture, "Whoever lost the connection skips the queue for five minutes", "[shard_service]")
{
	FillWorld();
	SECTION("within the time")
	{
		service->OnLeft(3, true);
		Login(5);
		REQUIRE(IsIn(5));
		now += 5 * Minute - 1;
		Login(3);
		CHECK(IsIn(3));
	}
	SECTION("too late")
	{
		service->OnLeft(3, true);
		Login(5);
		now += 5 * Minute;
		Login(3);
		CHECK(QueuedAt(3) == 1);
	}
	SECTION("a normal logout does not count")
	{
		service->OnLeft(3, false);
		Login(5);
		Login(3);
		CHECK(QueuedAt(3) == 1);
	}
}

TEST_CASE_METHOD(ServiceFixture, "Game masters skip the queue", "[shard_service]")
{
	FillWorld();
	PlacementRequest request = Request(5);
	request.isGameMaster = true;
	Login(request);
	CHECK(IsIn(5));
}

TEST_CASE_METHOD(ServiceFixture, "More capacity lets the queue in", "[shard_service]")
{
	Create(Limits(2), 1);
	Login(1);
	OpenAll();
	Login(2);
	REQUIRE(QueuedAt(2) == 1);
	service->OnNodeChanged(NodeA, { Alestia }, 2);
	CHECK(ready == std::vector<uint64>{ 2 });
}

TEST_CASE_METHOD(ServiceFixture, "An empty extra shard is closed", "[shard_service]")
{
	FillWorld();
	const InstanceId extra = link.requested[1].id;
	for (uint64 guid = 1; guid <= 4; ++guid)
	{
		if (ShardOf(guid) == extra)
		{
			service->OnLeft(guid, false);
		}
	}

	now += 10 * Minute - 1;
	service->Update();
	CHECK(link.closed.empty());

	now += 1;
	service->Update();
	service->Update();
	CHECK(link.closed == std::vector<InstanceId>{ extra, extra });

	// Until the node confirms, nobody is sent there any more.
	Login(8);
	OpenAll();
	CHECK(ShardOf(8) != extra);

	service->OnShardClosed(extra);
	service->Update();
	CHECK(link.closed.size() == 2);
	CHECK_FALSE(service->GetDirectory().Find(extra).has_value());
}

TEST_CASE_METHOD(ServiceFixture, "One shard per map takes everybody", "[shard_service]")
{
	Create(Limits(1), 100);
	for (uint64 guid = 1; guid <= 1000; ++guid)
	{
		Login(guid);
	}
	OpenAll();
	CHECK(link.requested.size() == 1);
	CHECK(std::all_of(logins.begin(), logins.end(), [](const auto& entry) { return std::holds_alternative<Placement>(entry.second); }));
	CHECK(logins.size() == 1000);
}

TEST_CASE_METHOD(ServiceFixture, "A game master follows into a full shard", "[shard_service]")
{
	FillWorld();
	const InstanceId shard = ShardOf(1);
	CHECK(service->PlaceInto(9, shard, LocaleIndex::enUS));
	CHECK(service->GetDirectory().GetShardOf(9) == shard);
	CHECK_FALSE(service->PlaceInto(9, InstanceId{}, LocaleIndex::enUS));
	CHECK(service->GetDirectory().GetShardOf(9) == shard);
}

TEST_CASE_METHOD(ServiceFixture, "Dungeon players count for the node of the instance", "[shard_service]")
{
	Create(Limits(3));
	service->OnNodeChanged(NodeB, { Alestia, Crypt }, 10000);
	CHECK(service->PlaceInDungeon(1, Crypt, NodeB) == NodeB);
	CHECK(service->PlaceInDungeon(2, Crypt, std::nullopt) == NodeA);
	CHECK_FALSE(service->PlaceInDungeon(3, 77, std::nullopt).has_value());
}

TEST_CASE_METHOD(ServiceFixture, "Entering a dungeon frees a place for the queue", "[shard_service]")
{
	FillWorld();
	Login(5);
	service->PlaceInDungeon(1, Crypt, std::nullopt);
	CHECK(ready == std::vector<uint64>{ 5 });
}

TEST_CASE_METHOD(ServiceFixture, "A player is told why they are not with their group", "[shard_service]")
{
	FillWorld();
	const uint64 friendInA = 1;
	PlacementRequest request = Request(9);
	request.groupLeader = friendInA;
	request.groupMembers = { friendInA, 9 };

	SECTION("the shard is full")
	{
		std::optional<Placement> placement;
		service->PlaceInto(8, ShardOf(friendInA), LocaleIndex::enUS);
		service->PlaceInGame(request, [&](const std::optional<Placement>& result) { placement = result; });
		REQUIRE(placement.has_value());
		CHECK(placement->shard != ShardOf(friendInA));
		CHECK(placement->groupShardFull);
		CHECK_FALSE(placement->groupRulePaused);
	}
	SECTION("they changed too often")
	{
		const InstanceId group = ShardOf(friendInA);
		const InstanceId other = group == link.requested[0].id ? link.requested[1].id : link.requested[0].id;
		service->PlaceInto(9, other, LocaleIndex::enUS);
		service->PlaceInto(9, group, LocaleIndex::enUS);
		service->PlaceInto(9, other, LocaleIndex::enUS);
		service->PlaceInto(9, group, LocaleIndex::enUS);
		service->PlaceInto(9, other, LocaleIndex::enUS);
		for (const uint64 guid : { 2, 3, 4 })
		{
			service->OnLeft(guid, false);
		}
		std::optional<Placement> placement;
		service->PlaceInGame(request, [&](const std::optional<Placement>& result) { placement = result; });
		REQUIRE(placement.has_value());
		CHECK(placement->shard == other);
		CHECK(placement->groupRulePaused);
		CHECK_FALSE(placement->groupShardFull);
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "recording_shard_link.h"

#include <chrono>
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
		RecordingShardLink link;
		std::unique_ptr<ShardService> service;
		std::vector<uint64> ready;
		std::vector<std::pair<uint64, uint32>> positions;
		std::map<uint64, LoginResult> logins;

		void Create(const ShardLimits& limits, const uint32 capacity = 10000)
		{
			service = std::make_unique<ShardService>(limits, link, link,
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
	CHECK(service->GetQueues() == std::map<MapId, uint32>{ { Alestia, 2 } });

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
	CHECK(service->PlaceInDungeon(1, Crypt, GenerateInstanceId(), NodeB) == NodeB);
	CHECK(service->PlaceInDungeon(2, Crypt, GenerateInstanceId(), std::nullopt) == NodeA);
	CHECK_FALSE(service->PlaceInDungeon(3, 77, GenerateInstanceId(), std::nullopt).has_value());
}

TEST_CASE_METHOD(ServiceFixture, "Entering a dungeon frees a place for the queue", "[shard_service]")
{
	FillWorld();
	Login(5);
	service->PlaceInDungeon(1, Crypt, GenerateInstanceId(), std::nullopt);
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
		for (const InstanceId& shard : { other, group, other, group, other })
		{
			service->PlaceInto(9, shard, LocaleIndex::enUS);
			service->OnEntered(9);
		}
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

namespace
{
	/// Two open shards. Player 1 is in First, the others where the test puts them.
	struct GroupFixture : ServiceFixture
	{
		static constexpr uint64 GroupId = 77;

		InstanceId first;
		InstanceId second;

		void CreateShards(const uint32 hardLimit = 10)
		{
			ShardLimits limits;
			limits.maxShardsPerMap = 2;
			limits.softLimit = 1;
			limits.hardLimit = hardLimit;
			Create(limits);
			Login(1);
			Login(2);
			OpenAll();
			first = ShardOf(1);
			second = ShardOf(2);
			REQUIRE(first != second);
			service->OnEntered(1);
			service->OnEntered(2);
		}

		/// Puts a further player into a shard.
		void Put(const uint64 guid, const InstanceId shard)
		{
			REQUIRE(service->PlaceInto(guid, shard, LocaleIndex::deDE));
			service->OnEntered(guid);
		}
	};
}

TEST_CASE_METHOD(GroupFixture, "A member in another shard is sent to the leader", "[shard_service][group]")
{
	CreateShards();
	service->ReconcileGroup(GroupId, 1, { 1, 2 });
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
	CHECK(link.moves[0].target == first);
	CHECK(link.moves[0].targetNode == NodeA);
	CHECK(service->GetDirectory().GetReservation(2) == first);

	SECTION("only once")
	{
		service->ReconcileGroup(GroupId, 1, { 1, 2 });
		service->Update();
		CHECK(link.moves.size() == 1);
		CHECK(link.cancelled.empty());
	}
	SECTION("and arrives there")
	{
		std::optional<Placement> placement;
		PlacementRequest request = Request(2);
		request.groupLeader = 1;
		request.groupMembers = { 1, 2 };
		service->PlaceInGame(request, [&](const std::optional<Placement>& result) { placement = result; });
		REQUIRE(placement.has_value());
		CHECK(placement->shard == first);
		service->OnEntered(2);
		service->ReconcileGroup(GroupId, 1, { 1, 2 });
		CHECK(link.moves.size() == 1);
		CHECK(link.cancelled.empty());
		CHECK(service->GetDirectory().GetReservation(2).is_nil());
	}
	SECTION("until the member leaves the group")
	{
		service->ReconcileGroup(GroupId, 1, { 1 });
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
		CHECK(service->GetDirectory().GetReservation(2).is_nil());
	}
	SECTION("until the member leaves the world")
	{
		service->OnLeft(2, false);
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
		CHECK(service->GetDirectory().GetReservation(2).is_nil());
	}
	SECTION("until the group is gone")
	{
		service->ForgetGroup(GroupId);
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
		CHECK(service->GetDirectory().GetReservation(2).is_nil());
		service->Update();
		CHECK(link.moves.size() == 1);
	}
	SECTION("until the shard of the leader is about to close")
	{
		service->Drain(first);
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
		CHECK(link.moves.size() == 1);
	}
	SECTION("until the member is no longer on the list")
	{
		service->ReconcileGroup(GroupId, 1, { 1 });
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
	}
	SECTION("but the other way round after the leader changed")
	{
		service->ReconcileGroup(GroupId, 2, { 1, 2 });
		CHECK(link.cancelled == std::vector<uint64>{ 2 });
		REQUIRE(link.moves.size() == 2);
		CHECK(link.moves[1].guid == 1);
		CHECK(link.moves[1].target == second);
	}
}

TEST_CASE_METHOD(GroupFixture, "Members on other maps and in dungeons stay where they are", "[shard_service][group]")
{
	CreateShards();
	service->PlaceInDungeon(2, Crypt, GenerateInstanceId(), std::nullopt);
	service->OnEntered(2);
	service->ReconcileGroup(GroupId, 1, { 1, 2, 99 });
	CHECK(link.moves.empty());
}

TEST_CASE_METHOD(GroupFixture, "Without the leader on the map the members meet where most of them are", "[shard_service][group]")
{
	CreateShards();
	Put(3, second);
	service->PlaceInDungeon(5, Crypt, GenerateInstanceId(), std::nullopt);
	service->ReconcileGroup(GroupId, 5, { 1, 2, 3, 5 });
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 1);
	CHECK(link.moves[0].target == second);
}

TEST_CASE_METHOD(GroupFixture, "A member is not sent on before it arrived", "[shard_service][group]")
{
	CreateShards();
	REQUIRE(service->PlaceInto(3, second, LocaleIndex::deDE));
	service->ReconcileGroup(GroupId, 1, { 1, 3 });
	CHECK(link.moves.empty());
	service->OnEntered(3);
	service->ReconcileGroup(GroupId, 1, { 1, 3 });
	CHECK(link.moves.size() == 1);
}

TEST_CASE_METHOD(GroupFixture, "The players of a lost worker leave before anybody gets their places", "[shard_service][group]")
{
	CreateShards(2);
	Put(3, first);
	Put(4, second);
	service->ReconcileGroup(GroupId, 1, { 1, 2, 4 });
	REQUIRE(link.moves.empty());

	// The place of the first one is not for the second, who is gone as well.
	service->OnWorkerLost({ 3, 2 });
	CHECK(service->GetDirectory().GetShardOf(2).is_nil());
	CHECK(service->GetDirectory().GetShardOf(3).is_nil());
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 4);
	CHECK(link.moves[0].target == first);
}

TEST_CASE_METHOD(GroupFixture, "A member follows as soon as the shard of the group has room", "[shard_service][group]")
{
	CreateShards(2);
	Put(3, first);
	service->ReconcileGroup(GroupId, 1, { 1, 2 });
	CHECK(link.moves.empty());
	service->Update();
	CHECK(link.moves.empty());

	// Somebody waits at the gate, but whoever is in the game comes first.
	Put(4, second);
	Login(5);
	REQUIRE(QueuedAt(5) == 1);
	service->OnLeft(3, false);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 2);
	CHECK(service->GetDirectory().GetReservation(2) == first);
	CHECK(ready.empty());
}

TEST_CASE_METHOD(GroupFixture, "Whoever changes shards all the time does not follow for a while", "[shard_service][group]")
{
	CreateShards();
	Put(2, first);
	Put(2, second);
	Put(2, first);
	Put(2, second);
	service->ReconcileGroup(GroupId, 1, { 1, 2 });
	CHECK(link.moves.empty());

	now += ShardDirectory::ShardChangeWindow;
	service->Update();
	CHECK(link.moves.size() == 1);
}

TEST_CASE_METHOD(GroupFixture, "A move that failed is tried again later", "[shard_service][group]")
{
	CreateShards();
	service->ReconcileGroup(GroupId, 1, { 1, 2 });
	REQUIRE(link.moves.size() == 1);

	const auto failAndWait = [this](const GameTime pause)
	{
		const size_t before = link.moves.size();
		service->OnMoveFailed(2, link.GetAttempt(2));
		now += pause - 1;
		service->Update();
		CHECK(link.moves.size() == before);
		CHECK(service->GetDirectory().GetReservation(2) == first);
		now += 1;
		service->Update();
		REQUIRE(link.moves.size() == before + 1);
		CHECK(link.moves.back().guid == 2);
		CHECK(link.moves.back().target == first);
		service->Update();
		CHECK(link.moves.size() == before + 1);
	};

	failAndWait(30 * Second);
	failAndWait(30 * Second);
	failAndWait(5 * Minute);
	failAndWait(5 * Minute);

	SECTION("sooner again once the way was free")
	{
		service->OnMoveGivenUp(2, link.GetAttempt(2));
		failAndWait(30 * Second);
	}
	SECTION("unless the member leaves the group")
	{
		service->OnMoveFailed(2, link.GetAttempt(2));
		service->ReconcileGroup(GroupId, 1, { 1 });
		now += 5 * Minute;
		const size_t before = link.moves.size();
		service->Update();
		CHECK(link.moves.size() == before);
	}
}

TEST_CASE_METHOD(GroupFixture, "A member that could not go in time is asked again at once", "[shard_service][group]")
{
	CreateShards();
	service->ReconcileGroup(GroupId, 1, { 1, 2 });
	service->OnMoveGivenUp(2, link.GetAttempt(2));
	REQUIRE(link.moves.size() == 2);
	CHECK(link.moves[1].target == first);
	CHECK(service->GetDirectory().GetReservation(2) == first);
}

TEST_CASE_METHOD(GroupFixture, "The end of a move nobody ordered changes nothing", "[shard_service][group]")
{
	CreateShards();
	service->OnMoveFailed(2, link.GetAttempt(2));
	service->OnMoveGivenUp(2, link.GetAttempt(2));
	now += 5 * Minute;
	service->Update();
	CHECK(link.moves.empty());
}

TEST_CASE_METHOD(GroupFixture, "A game master is sent to any open shard", "[shard_service][group]")
{
	CreateShards();
	service->ReconcileGroup(GroupId, 1, { 1, 2 });
	Put(3, second);
	service->ReconcileGroup(GroupId, 1, { 1, 2, 3 });
	Put(4, first);

	SECTION("in place of the move to the group")
	{
		link.cancelled.clear();
		REQUIRE(service->OrderMove(2, second) == false);
		REQUIRE(service->OrderMove(1, second));
		CHECK(service->IsMoving(1));
		CHECK(link.moves.back().guid == 1);
		CHECK(link.moves.back().target == second);
		CHECK(link.moves.back().kind == MoveKind::Now);
		CHECK(service->GetDirectory().GetReservation(1) == second);

		// The group has no say meanwhile.
		service->Update();
		service->ReconcileGroup(GroupId, 2, { 1, 2, 3 });
		service->Update();
		service->ReconcileGroup(GroupId, 2, { 2, 3 });
		CHECK(service->IsMoving(1));
		CHECK(std::count(link.cancelled.begin(), link.cancelled.end(), 1) == 0);
		CHECK(service->GetDirectory().GetReservation(1) == second);
	}
	SECTION("once, however it ends")
	{
		REQUIRE(service->OrderMove(4, second));
		const size_t before = link.moves.size();
		if (GENERATE(true, false))
		{
			service->OnMoveFailed(4, link.GetAttempt(4));
		}
		else
		{
			service->OnMoveGivenUp(4, link.GetAttempt(4));
		}
		CHECK_FALSE(service->IsMoving(4));
		CHECK(service->GetDirectory().GetReservation(4).is_nil());
		now += 5 * Minute;
		service->Update();
		CHECK(link.moves.size() == before);
	}
	SECTION("until it arrives")
	{
		REQUIRE(service->OrderMove(4, second));
		REQUIRE(service->PlaceInto(4, second, LocaleIndex::deDE));
		CHECK_FALSE(service->IsMoving(4));
		CHECK(service->GetDirectory().GetReservation(4).is_nil());
	}
	SECTION("but not to one that does not exist")
	{
		CHECK_FALSE(service->OrderMove(4, GenerateInstanceId()));
		CHECK_FALSE(service->IsMoving(4));
	}
}

TEST_CASE_METHOD(ServiceFixture, "Many groups cost the realm next to nothing per second", "[shard_service]")
{
	// All of this runs on the thread which carries the whole game traffic.
	constexpr uint64 Players = 1000;
	constexpr uint64 GroupSize = 5;

	ShardLimits limits;
	limits.maxShardsPerMap = GENERATE(1u, 2u);
	limits.softLimit = 500;
	limits.hardLimit = 1000;
	Create(limits);

	for (uint64 guid = 1; guid <= Players; ++guid)
	{
		Login(guid);
		OpenAll();
		service->OnEntered(guid);
	}
	for (uint64 leader = 1; leader <= Players; leader += GroupSize)
	{
		service->ReconcileGroup(leader, leader, { leader, leader + 1, leader + 2, leader + 3, leader + 4 });
	}

	constexpr int Rounds = 10;
	const auto start = std::chrono::steady_clock::now();
	for (int i = 0; i < Rounds; ++i)
	{
		now += constants::OneSecond;
		service->Update();
	}
	const auto perRound = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count() / Rounds;
	INFO(perRound << " ms per round");
	CHECK(perRound < 20);
}

TEST_CASE_METHOD(ServiceFixture, "The shards of the last hub go on", "[shard_service]")
{
	Create(ShardLimits{});
	const InstanceId shard = GenerateInstanceId();
	const InstanceId dungeon = GenerateInstanceId();
	service->OnShardReturned(NodeA, shard, Alestia, false);
	service->OnShardReturned(NodeA, dungeon, Crypt, true);

	const std::optional<ShardDirectory::Location> location = service->GetDirectory().Locate(shard);
	REQUIRE(location);
	CHECK(location->mapId == Alestia);
	CHECK(location->node == NodeA);
	CHECK(location->state == ShardState::Open);
	CHECK_FALSE(service->GetDirectory().Locate(dungeon));
	const std::optional<ShardDirectory::Location> place = service->GetDirectory().LocateDungeon(dungeon);
	REQUIRE(place);
	CHECK(place->mapId == Crypt);
	CHECK(place->node == NodeA);
	CHECK(place->state == ShardState::Open);

	Login(1);
	CHECK(ShardOf(1) == shard);
	CHECK(link.requested.empty());

	// Nobody was in it, and the node says when it is gone.
	service->OnShardClosed(dungeon);
	CHECK_FALSE(service->GetDirectory().LocateDungeon(dungeon));
}

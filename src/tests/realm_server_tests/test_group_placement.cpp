// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "memory_dungeon_database.h"
#include "message_bus_fixture.h"
#include "recording_shard_link.h"

#include "realm_server/services/placement/group_placement.h"

using namespace mmo;

namespace
{
	constexpr uint64 Party = 7;
	constexpr MapId Dungeon = 5;

	/// Three characters on one map: 100 is in First, 200 and 300 are in Second.
	struct PlacementFixture : MessageBusFixture, MemoryDungeonDatabaseFixture
	{
		RecordingShardLink link;
		ShardService shards{ TwoShards(), link, link, [](uint64, uint64) { return SocialRelation::None; }, []() { return GameTime(constants::OneHour); } };
		DungeonRecords records{ dungeonDatabase };
		GroupPlacement groups{ bus, shards, records };
		InstanceId first;
		InstanceId second;
		const InstanceId dungeon = InstanceId::from_string("a0f63e46-9c4b-42d1-b1df-8bbf37e7e50c").value();

		/// The second character on a map opens the second shard.
		static ShardLimits TwoShards()
		{
			ShardLimits limits;
			limits.maxShardsPerMap = 2;
			limits.softLimit = 1;
			limits.hardLimit = 10;
			return limits;
		}

		PlacementFixture()
		{
			shards.OnNodeChanged(1, { 0 }, 100);
			first = Enter(100);
			second = Enter(200);
			REQUIRE(first != second);
			EnterShard(300, second);
		}

		InstanceId Enter(const uint64 guid)
		{
			PlacementRequest request;
			request.characterGuid = guid;
			InstanceId shard;
			shards.PlaceInGame(request, [&shard](const std::optional<Placement>& placement) { shard = placement->shard; });
			shards.OnShardOpened(link.requested.back().id);
			shards.OnEntered(guid);
			return shard;
		}

		void EnterShard(const uint64 guid, const InstanceId& shard)
		{
			REQUIRE(shards.PlaceInto(guid, shard, LocaleIndex::enUS));
			shards.OnEntered(guid);
		}

		void Change(const uint64 leader, const std::vector<uint64>& members)
		{
			bus.Publish(Endpoint::Service(ServiceId::Groups), GroupChanged{ Party, leader, members });
			Deliver();
		}
	};
}

TEST_CASE_METHOD(PlacementFixture, "A new member is sent to the leader's shard", "[group_placement]")
{
	Change(100, { 100, 200 });
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 200);
	CHECK(link.moves[0].target == first);
	CHECK(groups.GetGroup(200) == Party);
	CHECK(groups.GetGroup(300) == 0);
}

TEST_CASE_METHOD(PlacementFixture, "A group gathers around a new leader", "[group_placement]")
{
	Change(100, { 100, 200 });
	Change(200, { 100, 200 });
	CHECK(link.cancelled == std::vector<uint64>{ 200 });
	REQUIRE(link.moves.size() == 2);
	CHECK(link.moves[1].guid == 100);
	CHECK(link.moves[1].target == second);
}

TEST_CASE_METHOD(PlacementFixture, "Who is no member any more stays where it is", "[group_placement]")
{
	Change(100, { 100, 200, 300 });
	CHECK(link.moves.size() == 2);
	Change(100, { 100, 300 });
	CHECK(link.cancelled == std::vector<uint64>{ 200 });
	CHECK(groups.GetGroup(200) == 0);

	Change(0, {});
	CHECK(link.cancelled == std::vector<uint64>{ 200, 300 });
	CHECK(groups.GetGroup(100) == 0);
	shards.Update();
	CHECK(link.moves.size() == 2);
}

TEST_CASE_METHOD(PlacementFixture, "A group whose members were all away gathers again", "[group_placement]")
{
	shards.OnLeft(100, false);
	shards.OnLeft(200, false);
	Change(100, { 100, 200 });
	EnterShard(100, second);
	groups.OnArrived(100);
	EnterShard(200, first);
	CHECK(link.moves.empty());
	groups.OnArrived(300);
	CHECK(link.moves.empty());
	groups.OnArrived(200);
	REQUIRE(link.moves.size() == 1);
	CHECK(link.moves[0].guid == 200);
}

TEST_CASE_METHOD(PlacementFixture, "Members share their dungeons", "[group_placement]")
{
	Change(100, { 100, 200 });
	CHECK_FALSE(groups.Bind(300, Dungeon, dungeon));
	REQUIRE(groups.Bind(200, Dungeon, dungeon));
	CHECK(groups.FindBinding(100, Dungeon) == dungeon);
	CHECK(groups.FindBinding(100, Dungeon + 1).is_nil());
	CHECK(groups.FindBinding(300, Dungeon).is_nil());
	CHECK(groups.GetBindings(100) == std::map<MapId, InstanceId>{ { Dungeon, dungeon } });
	CHECK(groups.GetBindings(300).empty());

	Change(100, { 100, 300 });
	CHECK(groups.FindBinding(300, Dungeon) == dungeon);
	CHECK(groups.FindBinding(200, Dungeon).is_nil());

	SECTION("until the dungeon is gone")
	{
		groups.RemoveBindings([this](const InstanceId& instance) { return instance == first; });
		CHECK(groups.FindBinding(100, Dungeon) == dungeon);
		groups.RemoveBindings([this](const InstanceId& instance) { return instance == dungeon; });
		CHECK(groups.FindBinding(100, Dungeon).is_nil());
	}
	SECTION("until the group ends")
	{
		Change(0, {});
		CHECK(groups.FindBinding(100, Dungeon).is_nil());
		Change(100, { 100, 200 });
		CHECK(groups.FindBinding(100, Dungeon).is_nil());
	}
}

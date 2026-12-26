// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.


#include "placement_fixture.h"

#include "game_protocol/game_protocol.h"

using namespace mmo;

namespace
{
	/// Placement of a new hub that hears of the shards and characters of the last one.
	struct ReturnedPlacesFixture : PlacementServiceFixture
	{
		static constexpr uint64 LastMove = 5000;

		Received<MoveCharacter> moves;
		Received<CancelMove> cancelled;

		explicit ReturnedPlacesFixture(const ShardLimits& limits = Limits(2, 100, 200)) : PlacementServiceFixture(limits)
		{
			Record(moves);
			Record(cancelled);
			service->Gather(LastMove);
		}

		/// A node has a shard, or a dungeon instance on any other map.
		InstanceId AddShard(const NodeId node = NodeA, const MapId map = Alestia)
		{
			const InstanceId id = GenerateInstanceId();
			service->GetShards().OnShardReturned(node, id, map, map != Alestia);
			return id;
		}

		void AddPlace(const uint64 character, const InstanceId& instance, const NodeId node = NodeA, const WorkerId worker = First, const bool isInWorld = true)
		{
			Tell(PlaceReturned{ character, character + 10000, instance, node, static_cast<uint8>(LocaleIndex::deDE), isInWorld }, worker);
		}

		void Open(const std::vector<NodeId>& awaited = {})
		{
			service->Open(awaited);
			Deliver();
		}
	};
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "A place counts whether it or its shard returns first", "[placement_service]")
{
	const MapId map = GENERATE(Alestia, Crypt);
	const bool isPlaceFirst = GENERATE(false, true);
	const InstanceId id = GenerateInstanceId();
	if (isPlaceFirst)
	{
		AddPlace(1, id);
	}
	service->GetShards().OnShardReturned(NodeA, id, map, map != Alestia);
	if (!isPlaceFirst)
	{
		AddPlace(1, id);
	}
	service->GetShards().OnNodeReturned(NodeA);
	Open();

	CHECK((map == Alestia ? Directory().GetShardOf(1) : Directory().GetDungeonOf(1)) == id);
	CHECK(Directory().ListNodes().at(0).players == 1);

	// Its session is known.
	Tell(LeavePlacement{ 1, 10001 });
	CHECK(Directory().ListNodes().at(0).players == 0);
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "A place in something the node does not have any more is gone", "[placement_service]")
{
	AddPlace(1, GenerateInstanceId());
	AddPlace(2, GenerateInstanceId(), NodeB);
	service->GetShards().OnNodeReturned(NodeA);
	CHECK(service->GetShards().IsReturning(2));
	Open();
	CHECK_FALSE(service->GetShards().IsReturning(2));
	const InstanceId shard = AddShard();
	service->GetShards().OnNodeReturned(NodeA);
	CHECK(Directory().Find(shard)->players == 0);
	CHECK(Directory().GetShardOf(2).is_nil());
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "A place on a missing node waits for the node", "[placement_service]")
{
	const InstanceId here = AddShard();
	const InstanceId there = GenerateInstanceId();
	AddPlace(1, here);
	AddPlace(2, there, NodeB);
	ChangeGroup(1, { 1, 2 });
	service->GetShards().OnNodeReturned(NodeA);
	Open({ NodeB });
	CHECK(Directory().GetShardOf(2).is_nil());
	CHECK(moves.empty());

	SECTION("and counts when it returns")
	{
		service->GetShards().OnNodeChanged(NodeB, { Alestia }, 1000);
		service->GetShards().OnShardReturned(NodeB, there, Alestia, false);
		service->GetShards().OnNodeReturned(NodeB);
		Deliver();
		CHECK(Directory().GetShardOf(2) == there);

		// The group sees that it is in two shards.
		REQUIRE_FALSE(moves.empty());
	}
	SECTION("and is dropped when it is lost")
	{
		service->GetShards().OnNodeLost(NodeB);
		service->GetShards().OnNodeChanged(NodeB, { Alestia }, 1000);
		service->GetShards().OnShardReturned(NodeB, there, Alestia, false);
		service->GetShards().OnNodeReturned(NodeB);
		CHECK(Directory().GetShardOf(2).is_nil());
	}
	SECTION("and goes with its session")
	{
		Tell(LeavePlacement{ 2, 10002 });
		service->GetShards().OnNodeChanged(NodeB, { Alestia }, 1000);
		service->GetShards().OnShardReturned(NodeB, there, Alestia, false);
		service->GetShards().OnNodeReturned(NodeB);
		CHECK(Directory().GetShardOf(2).is_nil());
	}
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "Nothing is merged, closed or gathered before the services open", "[placement_service]")
{
	const InstanceId first = AddShard();
	const InstanceId second = AddShard();
	const InstanceId dungeon = AddShard(NodeA, Crypt);
	ChangeGroup(1, { 1, 2 });
	AddPlace(1, first);
	Wait(ShardLimits().emptyShardTimeout + constants::OneMinute * 2);
	CHECK(service->GetShards().CloseShard(first, constants::OneMinute).has_value());
	CHECK(std::holds_alternative<RetireRefusal>(service->GetShards().RetireNode(NodeA, constants::OneMinute)));

	AddPlace(2, second);
	AddPlace(3, dungeon);
	CHECK(link.closed.empty());
	CHECK(moves.empty());
	CHECK(link.requested.empty());

	Open();
	REQUIRE(moves.size() == 1);
	CHECK(moves[0].second.character == 2);
	CHECK(moves[0].second.target == first);
	CHECK(Directory().GetDungeonOf(3) == dungeon);
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "Opening looks at all groups once", "[placement_service]")
{
	const InstanceId first = AddShard();
	const InstanceId second = AddShard();
	constexpr uint64 Pairs = 50;
	for (uint64 pair = 1; pair <= Pairs; ++pair)
	{
		ChangeGroup(pair * 2, { pair * 2, pair * 2 + 1 }, pair);
		AddPlace(pair * 2, first);
		AddPlace(pair * 2 + 1, second);
	}
	CHECK(moves.empty());
	Open();
	CHECK(moves.size() == Pairs);
	CHECK(cancelled.empty());
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "A move of the last hub ends without effect", "[placement_service]")
{
	const InstanceId first = AddShard();
	AddPlace(1, first);
	AddPlace(2, AddShard());
	ChangeGroup(1, { 1, 2 });
	Open();
	REQUIRE(moves.size() == 1);
	CHECK(moves[0].second.move == LastMove + 1);

	Tell(MoveEnded{ 2, 10002, 1 });
	Tell(MoveEnded{ 2, 10002, 1, 1 });
	CHECK(service->GetShards().IsMoving(2));
	CHECK(moves.size() == 1);

	// The move itself may still succeed.
	Tell(TakeReservedPlace{ 2, 10002, first });
	CHECK(Directory().GetShardOf(2) == first);
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "Who waited in the login queue asks again", "[placement_service]")
{
	AddPlace(1, InstanceId(), 0, First, false);
	AddPlace(2, InstanceId(), 0, Second, false);
	AddPlace(3, InstanceId(), 0, Second, false);
	Tell(LeaveQueue{ 3, 10003 }, Second);
	CHECK(queueMoved.empty());

	Open();
	REQUIRE(queueMoved.size() == 2);
	CHECK(queueMoved[0].first == First);
	CHECK(queueMoved[0].second.session == 10001);
	CHECK(queueMoved[0].second.position == 0);
	CHECK(queueMoved[1].first == Second);
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "Who asks for a place before the services open waits for it", "[placement_service]")
{
	Ask(Change(1, 11, Alestia));
	Ask(Change(2, 12, Alestia));
	Tell(LeavePlacement{ 2, 12 });
	CHECK(answers.empty());

	const InstanceId shard = AddShard();
	Open();
	REQUIRE(answers.contains(11));
	CHECK(answers[11].instance == shard);
	CHECK_FALSE(answers.contains(12));
	CHECK(link.requested.empty());
	CHECK(Directory().Find(shard)->players == 1);
}

namespace
{
	/// A new hub with what another one stored.
	struct ReturnedDungeonsFixture : ReturnedPlacesFixture
	{
		static constexpr MapPlace Outside{ Alestia, 1.0f, 2.0f, 3.0f, 1.5f };

		void Load(const MemoryDungeonDatabase& stored)
		{
			dungeons = stored;
			service->Load();
			REQUIRE(service->IsLoaded());
		}

		void Bind(const BindingOwner kind, const uint64 owner, const InstanceId& instance) { dungeons.StoreDungeonBinding({ kind, owner, Crypt, instance }); }

		void SetEntrance(const uint64 character, const InstanceId& instance)
		{
			dungeons.StoreDungeonEntrance({ character, Alestia, Vector3(1.0f, 2.0f, 3.0f), 1.5f, instance });
		}

		static PlaceCharacter GoInside(const uint64 character, const uint64 session)
		{
			PlaceCharacter request = Change(character, session, Crypt);
			request.hasEntrance = 1;
			request.entrance = Outside;
			return request;
		}

		/// Where a character comes out if it leaves the game and logs in inside of the crypt.
		CharacterPlaced LogInAgain(const uint64 character)
		{
			Tell(LeavePlacement{ character, character + 10000 });
			Ask(Login(character, character + 20000, Crypt));
			OpenShards();
			REQUIRE(answers.contains(character + 20000));
			return answers[character + 20000];
		}
	};
}

TEST_CASE("The dungeons of characters and groups are found again by the next hub", "[dungeon_places]")
{
	PlacementServiceFixture last;
	last.ChangeGroup(2, { 2, 3 });
	const InstanceId own = last.Enter(ReturnedDungeonsFixture::GoInside(1, 11));
	const InstanceId shared = last.Enter(ReturnedDungeonsFixture::GoInside(2, 12));
	const uint32 writes = last.dungeons.writes;

	// Nothing has changed.
	last.Enter(PlacementServiceFixture::Change(2, 13, Crypt));
	CHECK(last.dungeons.writes == writes);

	ReturnedDungeonsFixture f;
	f.Load(last.dungeons);
	f.ChangeGroup(2, { 2, 3 });
	f.service->GetShards().OnShardReturned(NodeA, own, Crypt, true);
	f.service->GetShards().OnShardReturned(NodeA, shared, Crypt, true);
	f.service->GetShards().OnNodeReturned(NodeA);
	f.Open();
	f.Wait(constants::OneMinute * 2);
	CHECK(f.Enter(PlacementServiceFixture::Change(3, 21, Crypt)) == shared);
	CHECK(f.Enter(PlacementServiceFixture::Change(1, 22, Crypt)) == own);
}

TEST_CASE_METHOD(ReturnedDungeonsFixture, "Dungeons nobody has any more are forgotten once all nodes are here", "[dungeon_places]")
{
	const InstanceId here = GenerateInstanceId();
	const InstanceId there = GenerateInstanceId();
	Bind(BindingOwner::Character, 1, here);
	Bind(BindingOwner::Character, 2, there);
	Bind(BindingOwner::Group, Party, there);
	Bind(BindingOwner::Group, 99, here);
	Load(MemoryDungeonDatabase(dungeons));
	ChangeGroup(3, { 3, 4 });
	service->GetShards().OnShardReturned(NodeA, here, Crypt, true);
	service->GetShards().OnNodeReturned(NodeA);

	SECTION("at once if none is missing")
	{
		Open();
		Wait(constants::OneMinute * 2);
		REQUIRE(dungeons.bindings.size() == 1);
		CHECK(std::get<1>(dungeons.bindings.begin()->first) == 1);
	}
	SECTION("but not while one is missing")
	{
		Open({ NodeB });
		Wait(constants::OneMinute * 2);
		CHECK(dungeons.bindings.size() == 4);

		const bool isLost = GENERATE(true, false);
		if (isLost)
		{
			service->GetShards().OnNodeLost(NodeB);
		}
		else
		{
			service->GetShards().OnNodeChanged(NodeB, { Crypt }, 1000);
			service->GetShards().OnShardReturned(NodeB, there, Crypt, true);
			service->GetShards().OnNodeReturned(NodeB);
		}
		Wait(constants::OneMinute * 2);

		// Group 99 does not exist any more.
		CHECK(dungeons.bindings.size() == (isLost ? 1 : 3));
	}
}

TEST_CASE("The dungeons of a disbanded group are forgotten", "[dungeon_places]")
{
	PlacementServiceFixture f;
	f.ChangeGroup(2, { 2, 3 });
	f.Enter(ReturnedDungeonsFixture::GoInside(2, 12));
	CHECK(f.dungeons.bindings.size() == 1);
	f.ChangeGroup(0, {});
	CHECK(f.dungeons.bindings.empty());
}

TEST_CASE("Who logs in inside of a dungeon that ended with the realm is put outside", "[dungeon_places]")
{
	PlacementServiceFixture last;
	const InstanceId instance = last.Enter(ReturnedDungeonsFixture::GoInside(1, 11));
	REQUIRE(last.dungeons.entrances.size() == 1);
	CHECK(last.dungeons.entrances[1].instance == instance);

	PlacementServiceFixture f;
	f.dungeons = last.dungeons;
	f.service->Load();
	f.Enter(PlacementServiceFixture::Login(1, 21, Crypt));
	const CharacterPlaced& placed = f.answers[21];
	CHECK(placed.isMoved != 0);
	CHECK(placed.place.map == Alestia);
	CHECK(placed.place.x == 1.0f);
	CHECK(placed.place.facing == 1.5f);

	// It is outside now.
	CHECK(f.dungeons.entrances.empty());
}

TEST_CASE_METHOD(ReturnedDungeonsFixture, "A visitor is still one with a new hub", "[dungeon_places]")
{
	const InstanceId instance = GenerateInstanceId();
	SetEntrance(1, InstanceId());
	SetEntrance(2, InstanceId());
	SetEntrance(3, instance);
	Bind(BindingOwner::Character, 2, instance);
	Load(MemoryDungeonDatabase(dungeons));
	for (const uint64 character : { 1, 2, 3 })
	{
		AddPlace(character, instance);
	}
	service->GetShards().OnShardReturned(NodeA, instance, Crypt, true);
	service->GetShards().OnNodeReturned(NodeA);
	Open();

	CHECK(LogInAgain(1).isMoved != 0);
	CHECK(LogInAgain(2).instance == instance);
	CHECK(LogInAgain(3).instance == instance);
}

TEST_CASE_METHOD(ReturnedDungeonsFixture, "Who arrives before its dungeon has returned is in there", "[dungeon_places]")
{
	const InstanceId instance = GenerateInstanceId();
	SetEntrance(1, InstanceId());
	Bind(BindingOwner::Character, 1, instance);
	Load(MemoryDungeonDatabase(dungeons));
	AddPlace(1, instance, NodeA, First, false);
	Tell(CharacterArrived{ 1, 10001 });
	service->GetShards().OnShardReturned(NodeA, instance, Crypt, true);
	service->GetShards().OnNodeReturned(NodeA);
	Open();

	REQUIRE(dungeons.entrances.contains(1));
	CHECK(dungeons.entrances[1].instance == instance);
	CHECK(LogInAgain(1).instance == instance);
}

TEST_CASE_METHOD(ReturnedPlacesFixture, "Nobody is moved while it still loads the world", "[placement_service]")
{
	const InstanceId first = AddShard();
	const InstanceId second = AddShard();
	AddPlace(1, first);
	AddPlace(2, second, NodeA, First, false);
	ChangeGroup(1, { 1, 2 });
	Open();
	CHECK(Directory().GetShardOf(2) == second);
	CHECK(moves.empty());
}

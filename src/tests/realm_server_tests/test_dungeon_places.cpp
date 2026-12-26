// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_fixture.h"

#include "realm_server/services/placement/dungeon_places.h"

using namespace mmo;

namespace
{
	/// Character 1 leads a group with 2 and 3. Character 4 is alone.
	struct DungeonPlacesFixture : MessageBusFixture, MemoryDungeonDatabaseFixture
	{
		RecordingShardLink link;
		ShardService shards{ ShardLimits(), link, link, [](uint64, uint64) { return SocialRelation::None; }, [this]() { return now; } };
		DungeonRecords records{ dungeonDatabase };
		GroupPlacement groups{ bus, shards, records };
		DungeonPlaces places{ shards.GetDirectory(), groups, records };

		DungeonPlacesFixture()
		{
			shards.OnNodeChanged(NodeA, { Alestia, Crypt, Tower }, 1000);
			SetGroup(1, { 1, 2, 3 });
		}

		void SetGroup(const uint64 leader, const std::vector<uint64>& members)
		{
			bus.Publish(Endpoint::Service(ServiceId::Groups), GroupChanged{ Party, leader, members });
			Deliver();
		}

		/// A character gets a place in a dungeon, in a new instance unless one is given.
		InstanceId Place(const uint64 character, const MapId map = Crypt, const bool isVisitor = false, InstanceId instance = {})
		{
			if (instance.is_nil())
			{
				instance = GenerateInstanceId();
			}
			REQUIRE(shards.PlaceInDungeon(character, map, instance, NodeA));
			shards.OnShardOpened(instance);
			places.OnPlaced(character, map, instance, isVisitor);
			places.OnArrived(character);
			return instance;
		}

		DungeonPlaces::Choice Choose(const uint64 character, const bool isLogin = false, const InstanceId& wanted = {}, const MapId map = Crypt) const
		{
			PlaceCharacter request;
			request.character = character;
			request.map = map;
			request.isLogin = isLogin;
			request.wanted = wanted;
			return places.Choose(request);
		}

		/// Whether the character gets an instance nobody has.
		bool GetsNew(const uint64 character, const bool isLogin = false) const
		{
			const DungeonPlaces::Choice choice = Choose(character, isLogin);
			return !choice.outside && !choice.instance.is_nil() && !shards.GetDirectory().LocateDungeon(choice.instance);
		}
	};
}

TEST_CASE_METHOD(DungeonPlacesFixture, "The instance somebody wants to visit comes first", "[dungeon_places]")
{
	const InstanceId ofGroup = Place(2);
	const InstanceId other = Place(4);
	CHECK(Choose(3).instance == ofGroup);
	const DungeonPlaces::Choice choice = Choose(3, false, other);
	CHECK(choice.instance == other);
	CHECK(choice.isVisitor);
	CHECK_FALSE(Choose(3).isVisitor);
}

TEST_CASE_METHOD(DungeonPlacesFixture, "The instance of the group comes before the leader's and one's own", "[dungeon_places]")
{
	SetGroup(1, {});
	const InstanceId ofLeader = Place(1);
	const InstanceId own = Place(3);
	const InstanceId ofGroup = Place(2);
	SetGroup(1, { 1, 2, 3 });

	// Nothing is bound yet.
	CHECK(Choose(3).instance == ofLeader);

	Place(2, Crypt, false, ofGroup);
	CHECK(Choose(3).instance == ofGroup);
	CHECK(Choose(1).instance == ofGroup);

	// Another map has nothing to do with it.
	CHECK(Choose(3, false, {}, Tower).instance != ofGroup);
	CHECK(Choose(3, false, {}, Tower).instance != ofLeader);

	shards.OnShardClosed(ofGroup);
	CHECK(Choose(3).instance == ofLeader);

	SECTION("the leader is elsewhere")
	{
		shards.OnLeft(1, false);
		CHECK(Choose(3).instance == own);
		shards.OnShardClosed(own);
		CHECK(GetsNew(3));
	}
	SECTION("the leader only visits somebody")
	{
		Place(1, Crypt, true, ofLeader);
		CHECK(Choose(3).instance == own);
		Place(1, Crypt, false, ofLeader);
		CHECK(Choose(3).instance == ofLeader);
	}
	SECTION("the leader went on from there into one of its own")
	{
		SetGroup(1, {});
		Place(1, Crypt, true, own);
		const InstanceId next = Place(1);
		SetGroup(1, { 1, 2, 3 });
		CHECK(Choose(2).instance == next);
	}
	SECTION("the leader comes back alone")
	{
		shards.OnShardClosed(ofLeader);
		CHECK(GetsNew(1));
	}
}

TEST_CASE_METHOD(DungeonPlacesFixture, "A visitor binds nobody", "[dungeon_places]")
{
	const InstanceId other = Place(4);
	Place(2, Crypt, true, other);
	CHECK(places.GetBindings(2).empty());
	CHECK(GetsNew(3));
	CHECK(GetsNew(2));
}

TEST_CASE_METHOD(DungeonPlacesFixture, "Members who enter at the same moment meet", "[dungeon_places]")
{
	const InstanceId instance = Choose(2).instance;
	REQUIRE(shards.PlaceInDungeon(2, Crypt, instance, std::nullopt));
	places.OnPlaced(2, Crypt, instance, false);
	CHECK(Choose(3).instance == instance);
}

TEST_CASE_METHOD(DungeonPlacesFixture, "Who becomes a member on the way into a dungeon opens it for the group", "[dungeon_places]")
{
	SetGroup(1, {});
	const InstanceId instance = Choose(2).instance;
	REQUIRE(shards.PlaceInDungeon(2, Crypt, instance, NodeA));
	shards.OnShardOpened(instance);
	places.OnPlaced(2, Crypt, instance, false);

	SECTION("the group has none yet")
	{
		SetGroup(1, { 1, 2, 3 });
		places.OnArrived(2);
		CHECK(Choose(1).instance == instance);
		CHECK(Choose(3).instance == instance);
	}
	SECTION("the group has one already")
	{
		SetGroup(1, { 1, 3 });
		const InstanceId ofGroup = Place(3);
		SetGroup(1, { 1, 2, 3 });
		places.OnArrived(2);
		CHECK(Choose(1).instance == ofGroup);
	}
	SECTION("the leader is in one")
	{
		const InstanceId ofLeader = Place(1);
		SetGroup(1, { 1, 2, 3 });
		places.OnArrived(2);
		CHECK(Choose(3).instance == ofLeader);
	}
	SECTION("without a group it stays the character's own")
	{
		places.OnArrived(2);
		CHECK(Choose(2).instance == instance);
		CHECK(GetsNew(3));
	}
}

TEST_CASE_METHOD(DungeonPlacesFixture, "Everybody of a group has its instance open, each once", "[dungeon_places]")
{
	SetGroup(1, {});
	const InstanceId instance = Place(2);
	SetGroup(1, { 1, 2, 3 });
	Place(2, Crypt, false, instance);
	CHECK(places.GetBound(instance) == std::vector<uint64>{ 1, 2, 3 });

	shards.OnShardClosed(instance);
	places.RemoveClosed();
	CHECK(places.GetBound(instance).empty());
}

TEST_CASE_METHOD(DungeonPlacesFixture, "A character finds its own instance until it closes", "[dungeon_places]")
{
	const InstanceId own = Place(4);
	const InstanceId tower = Place(4, Tower);
	shards.OnLeft(4, true);
	CHECK(Choose(4).instance == own);
	CHECK(Choose(4, true).instance == own);
	CHECK(GetsNew(5));
	CHECK(places.GetBindings(4) == std::map<MapId, InstanceId>{ { Crypt, own }, { Tower, tower } });
	CHECK(places.GetBound(own) == std::vector<uint64>{ 4 });
	CHECK(places.GetBindings(5).empty());

	shards.OnShardClosed(own);
	CHECK(GetsNew(4));
	CHECK(places.GetBindings(4) == std::map<MapId, InstanceId>{ { Tower, tower } });
	places.RemoveClosed();
	CHECK(places.GetBound(own).empty());
	CHECK(Choose(4, false, {}, Tower).instance == tower);
}

TEST_CASE_METHOD(DungeonPlacesFixture, "A login inside of a dungeon that is gone goes outside", "[dungeon_places]")
{
	// Nothing is known about where it came from.
	CHECK(GetsNew(4, true));

	const DungeonEntrance entrance{ Alestia, Vector3(1.0f, 2.0f, 3.0f), 1.5f, {} };
	places.SetEntrance(4, entrance);
	const InstanceId instance = Place(4);

	// From one dungeon into the next.
	const InstanceId tower = Place(4, Tower);
	shards.OnLeft(4, false);
	CHECK(Choose(4, true, {}, Tower).instance == tower);
	shards.OnShardClosed(tower);

	const DungeonPlaces::Choice choice = Choose(4, true, {}, Tower);
	REQUIRE(choice.outside);
	CHECK(choice.outside->mapId == Alestia);
	CHECK(choice.outside->position == Vector3(1.0f, 2.0f, 3.0f));
	CHECK(choice.outside->facing == 1.5f);

	// Only at a login.
	CHECK_FALSE(Choose(4, false, {}, Tower).outside);
	CHECK_FALSE(Choose(4, true, instance, Tower).outside);

	SECTION("as long as it did not arrive outside")
	{
		CHECK(Choose(4, true, {}, Tower).outside);
		places.OnArrived(4);
		CHECK_FALSE(Choose(4, true, {}, Tower).outside);
	}
}

TEST_CASE_METHOD(DungeonPlacesFixture, "A login finds the instance it was in without being bound to it", "[dungeon_places]")
{
	places.SetEntrance(3, { Alestia, Vector3(1.0f, 2.0f, 3.0f), 1.5f, {} });
	const InstanceId instance = Place(3);
	shards.OnLeft(3, false);
	SetGroup(1, { 1, 2 });
	CHECK(Choose(3, true).instance == instance);
	CHECK(GetsNew(3));

	// The group it is in now plays elsewhere.
	SetGroup(1, { 1, 2, 3 });
	Place(2);
	CHECK(Choose(3, true).outside);
}

TEST_CASE_METHOD(DungeonPlacesFixture, "A visitor does not come back into the instance with a login", "[dungeon_places]")
{
	places.SetEntrance(3, { Alestia, Vector3(1.0f, 2.0f, 3.0f), 1.5f, {} });
	const InstanceId instance = Place(4);
	Place(3, Crypt, true, instance);
	shards.OnLeft(3, false);
	CHECK(Choose(3, true).outside);

	// The next hub knows it as well.
	CHECK(dungeons.entrances.contains(3));
}

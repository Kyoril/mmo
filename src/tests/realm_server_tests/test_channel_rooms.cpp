// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/channels/channel_rooms.h"

using namespace mmo;

namespace
{
	constexpr uint64 NoGroup = 0;
	constexpr uint8 English = 0;
	constexpr uint8 German = 1;

	RoomMember Someone(const uint64 character, const uint64 group = NoGroup, const uint8 language = English)
	{
		return { character, group, language };
	}
}

TEST_CASE("Up to the limit there is one room", "[channels]")
{
	ChannelRooms rooms{ 2000 };
	for (uint64 character = 1; character <= 2000; ++character)
	{
		REQUIRE(rooms.Add(Someone(character)) == 0);
	}
	CHECK(rooms.GetRoomCount() == 1);

	CHECK(rooms.Add(Someone(2001)) == 1);
	CHECK(rooms.GetRoomCount() == 2);
	CHECK(rooms.Find(2000) == RoomId(0));
	CHECK(rooms.Find(2001) == RoomId(1));
	CHECK_FALSE(rooms.Find(2002));
}

TEST_CASE("A size of 0 means one room for everybody", "[channels]")
{
	ChannelRooms rooms{ 0 };
	for (uint64 character = 1; character <= 5000; ++character)
	{
		REQUIRE(rooms.Add(Someone(character)) == 0);
	}
	CHECK(rooms.GetRoomCount() == 1);
}

TEST_CASE("Group members meet in one room", "[channels]")
{
	ChannelRooms rooms{ 4 };
	for (uint64 character = 1; character <= 4; ++character)
	{
		rooms.Add(Someone(character));
	}
	REQUIRE(rooms.Add(Someone(5, 77)) == 1);

	// The first room is as empty as the second now, and has the members of another group.
	rooms.Remove(1);
	rooms.Remove(2);
	REQUIRE(rooms.Add(Someone(6, 88)) == 0);
	CHECK(rooms.Add(Someone(7, 77)) == 1);
	CHECK(rooms.Add(Someone(8, 88)) == 0);
}

TEST_CASE("The room with most of the group is chosen", "[channels]")
{
	ChannelRooms rooms{ 3 };
	rooms.Add(Someone(1, 77));
	rooms.Add(Someone(2));
	rooms.Add(Someone(3));
	REQUIRE(rooms.Add(Someone(4, 77)) == 1);
	REQUIRE(rooms.Add(Someone(5, 77)) == 1);

	rooms.Remove(2);
	rooms.Remove(3);
	CHECK(rooms.Add(Someone(6, 77)) == 1);
}

TEST_CASE("A full room is not used, not even for the group", "[channels]")
{
	ChannelRooms rooms{ 2 };
	rooms.Add(Someone(1, 77));
	rooms.Add(Someone(2, 77));
	CHECK(rooms.Add(Someone(3, 77)) == 1);
}

TEST_CASE("Without a group the language decides", "[channels]")
{
	ChannelRooms rooms{ 3 };
	rooms.Add(Someone(1));
	rooms.Add(Someone(2));
	rooms.Add(Someone(3));
	REQUIRE(rooms.Add(Someone(4, NoGroup, German)) == 1);
	rooms.Remove(3);

	// The first room is fuller, but nobody there speaks German.
	CHECK(rooms.Add(Someone(5, NoGroup, German)) == 1);
	CHECK(rooms.Add(Someone(6, 99, English)) == 0);
}

TEST_CASE("Otherwise the fullest room with a free place is used", "[channels]")
{
	ChannelRooms rooms{ 3 };
	for (uint64 character = 1; character <= 5; ++character)
	{
		rooms.Add(Someone(character));
	}
	rooms.Remove(1);
	rooms.Remove(2);

	// One English speaker is left in the first room, two are in the second.
	CHECK(rooms.Add(Someone(6, NoGroup, German)) == 1);
}

TEST_CASE("Who left does not count for the choice of a room", "[channels]")
{
	// Two rooms with one member each. The first one had German members and a group once.
	ChannelRooms rooms{ 3 };
	rooms.Add(Someone(1, 77, German));
	rooms.Add(Someone(2, 77, German));
	rooms.Add(Someone(3));
	rooms.Add(Someone(4));
	rooms.Add(Someone(5));
	REQUIRE(rooms.Find(5) == RoomId(1));
	rooms.Remove(1);
	rooms.Remove(2);

	SECTION("Group")
	{
		CHECK(rooms.Add(Someone(6, 77)) == 1);
	}

	SECTION("Language")
	{
		CHECK(rooms.Add(Someone(6, NoGroup, German)) == 1);
	}
}

TEST_CASE("An empty room is closed and its number used again", "[channels]")
{
	ChannelRooms rooms{ 1 };
	rooms.Add(Someone(1));
	rooms.Add(Someone(2));
	rooms.Add(Someone(3));
	REQUIRE(rooms.GetRoomCount() == 3);

	rooms.Remove(2);
	CHECK(rooms.GetRoomCount() == 2);
	CHECK_FALSE(rooms.Find(2));
	CHECK(rooms.Add(Someone(4)) == 1);

	// The first room stays, even if nobody is in it.
	rooms.Remove(1);
	CHECK(rooms.GetRoomCount() == 3);
	CHECK(rooms.Add(Someone(5)) == 0);
}

TEST_CASE("Adding twice keeps the room", "[channels]")
{
	ChannelRooms rooms{ 1 };
	rooms.Add(Someone(1));
	rooms.Add(Someone(2));
	rooms.Remove(1);

	CHECK(rooms.Add(Someone(2)) == 1);
	CHECK(rooms.Find(2) == RoomId(1));
	rooms.Remove(2);
	rooms.Remove(2);
	CHECK_FALSE(rooms.Find(2));
	CHECK(rooms.GetRoomCount() == 1);
}

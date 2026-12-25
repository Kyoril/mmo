// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/placement/dungeon_entrances.h"
#include "realm_server/services/placement/shard_directory.h"

using namespace mmo;

TEST_CASE("A character is remembered outside its dungeon until it leaves", "[dungeon_entrances]")
{
	DungeonEntrances entrances;
	CHECK_FALSE(entrances.Find(1));

	entrances.Set(1, { 0, Vector3(5.0f, 6.0f, 7.0f), 1.5f });
	REQUIRE(entrances.Find(1));
	CHECK(entrances.Find(1)->mapId == 0);
	CHECK(entrances.Find(1)->position == Vector3(5.0f, 6.0f, 7.0f));
	CHECK(entrances.Find(1)->facing == Approx(1.5f));
	CHECK_FALSE(entrances.Find(2));

	entrances.Remove(1);
	CHECK_FALSE(entrances.Find(1));
}

TEST_CASE("A character gets out of the dungeon if its instance is gone", "[dungeon_entrances]")
{
	DungeonEntrances entrances;
	const InstanceId old = GenerateInstanceId();
	const InstanceId other = GenerateInstanceId();
	entrances.Set(1, { 0, Vector3(5.0f, 6.0f, 7.0f), 1.5f });

	// On the way into the dungeon the character stands at its beginning.
	CHECK_FALSE(entrances.FindIfInstanceIsGone(1, other, true));

	entrances.SetInstance(1, old);
	CHECK_FALSE(entrances.FindIfInstanceIsGone(1, old, true));
	CHECK(entrances.FindIfInstanceIsGone(1, old, false));
	CHECK(entrances.FindIfInstanceIsGone(1, InstanceId{}, false));

	// The group is in a new instance by now.
	CHECK(entrances.FindIfInstanceIsGone(1, other, true));

	// Nothing is known about this one, not even where it came from.
	entrances.SetInstance(2, old);
	CHECK_FALSE(entrances.FindIfInstanceIsGone(2, other, false));
}

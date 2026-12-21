// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A character that logs in again while its previous world node still saves it would be loaded with
// old data, and the late save of the previous node would then overwrite the new session.

#include "catch.hpp"

#include "realm_server/character_ownership.h"

using namespace mmo;

namespace
{
	constexpr uint64 Alice = 1;
	constexpr uint64 Bob = 2;
	constexpr NodeId NodeA = 10;
	constexpr NodeId NodeB = 11;
}

TEST_CASE("A character nobody owns is available at once", "[character_ownership]")
{
	CharacterOwnership ownership;
	int calls = 0;
	ownership.WhenReleased(Alice, [&] { ++calls; });
	CHECK(calls == 1);
	CHECK_FALSE(ownership.GetOwner(Alice).has_value());
}

TEST_CASE("An owned character is available after its node released it", "[character_ownership]")
{
	CharacterOwnership ownership;
	ownership.Acquire(Alice, NodeA);
	CHECK(ownership.GetOwner(Alice) == NodeA);

	int calls = 0;
	ownership.WhenReleased(Alice, [&] { ++calls; });
	CHECK(calls == 0);

	ownership.Release(Alice, NodeA);
	CHECK(calls == 1);

	// Answered once only.
	ownership.Acquire(Alice, NodeA);
	ownership.Release(Alice, NodeA);
	CHECK(calls == 1);
}

TEST_CASE("A late release of a previous node changes nothing", "[character_ownership]")
{
	CharacterOwnership ownership;
	ownership.Acquire(Alice, NodeA);
	ownership.Acquire(Alice, NodeB);

	int calls = 0;
	ownership.WhenReleased(Alice, [&] { ++calls; });
	ownership.Release(Alice, NodeA);
	CHECK(calls == 0);
	CHECK(ownership.GetOwner(Alice) == NodeB);
}

TEST_CASE("Losing a node releases its characters and no others", "[character_ownership]")
{
	CharacterOwnership ownership;
	ownership.Acquire(Alice, NodeA);
	ownership.Acquire(Bob, NodeB);

	int alice = 0;
	int bob = 0;
	ownership.WhenReleased(Alice, [&] { ++alice; });
	ownership.WhenReleased(Bob, [&] { ++bob; });
	ownership.ReleaseNode(NodeA);

	CHECK(alice == 1);
	CHECK(bob == 0);
	CHECK_FALSE(ownership.GetOwner(Alice).has_value());
	CHECK(ownership.GetOwner(Bob) == NodeB);
}

TEST_CASE("A waiting caller may take the character over right away", "[character_ownership]")
{
	CharacterOwnership ownership;
	ownership.Acquire(Alice, NodeA);
	ownership.WhenReleased(Alice, [&] { ownership.Acquire(Alice, NodeB); });

	SECTION("after a release")
	{
		ownership.Release(Alice, NodeA);
	}
	SECTION("after losing the node")
	{
		ownership.ReleaseNode(NodeA);
	}

	CHECK(ownership.GetOwner(Alice) == NodeB);
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/shard_match.h"

using namespace mmo;

namespace
{
	ShardStandIn MakeCreature(const uint32 entry, const Vector3& position, const bool isMoving = false)
	{
		return { entry, ObjectTypeId::Unit, position, isMoving };
	}
}

TEST_CASE("The same creature at the same place is a stand-in", "[shard_match]")
{
	const std::vector<ShardStandIn> old { MakeCreature(5, Vector3(10.0f, 0.0f, 10.0f)) };

	CHECK(FindStandIn(MakeCreature(5, Vector3(10.3f, 0.0f, 10.0f)), old) == std::optional<size_t>(0));
	CHECK_FALSE(FindStandIn(MakeCreature(5, Vector3(10.6f, 0.0f, 10.0f)), old).has_value());
	CHECK_FALSE(FindStandIn(MakeCreature(6, Vector3(10.0f, 0.0f, 10.0f)), old).has_value());
	CHECK_FALSE(FindStandIn(MakeCreature(5, Vector3(10.0f, 0.0f, 10.0f)), {}).has_value());
}

TEST_CASE("An object is no stand-in for a creature of the same entry", "[shard_match]")
{
	const std::vector<ShardStandIn> old { { 5, ObjectTypeId::Object, Vector3::Zero, false } };
	CHECK_FALSE(FindStandIn(MakeCreature(5, Vector3::Zero), old).has_value());
	CHECK(FindStandIn({ 5, ObjectTypeId::Object, Vector3::Zero, false }, old).has_value());
}

TEST_CASE("Whoever moves has no stand-in", "[shard_match]")
{
	CHECK_FALSE(FindStandIn(MakeCreature(5, Vector3::Zero, true), { MakeCreature(5, Vector3::Zero) }).has_value());
	CHECK_FALSE(FindStandIn(MakeCreature(5, Vector3::Zero), { MakeCreature(5, Vector3::Zero, true) }).has_value());
}

TEST_CASE("The nearest of several stand-ins wins", "[shard_match]")
{
	const std::vector<ShardStandIn> old
	{
		MakeCreature(5, Vector3(0.4f, 0.0f, 0.0f)),
		MakeCreature(5, Vector3(0.1f, 0.0f, 0.0f)),
		MakeCreature(5, Vector3(0.2f, 0.0f, 0.0f))
	};
	CHECK(FindStandIn(MakeCreature(5, Vector3::Zero), old) == std::optional<size_t>(1));
}

TEST_CASE("Players never match", "[shard_match]")
{
	const ShardStandIn player { 0, ObjectTypeId::Player, Vector3::Zero, false };
	CHECK_FALSE(FindStandIn(player, { player }).has_value());
}

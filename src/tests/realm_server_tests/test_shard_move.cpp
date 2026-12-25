// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_server/sessions/shard_move.h"
#include "services/placement/shard_directory.h"

#include "catch.hpp"

using namespace mmo;

namespace
{
	const InstanceId Shard = GenerateInstanceId();
	const InstanceId OtherShard = GenerateInstanceId();

	MoveCharacter MakeOrder(const uint64 number, const InstanceId& target, const MoveKind kind = MoveKind::WhenFree)
	{
		return { 1, 11, number, target, 1, kind };
	}
}

TEST_CASE("Late news of an older order do not end the current one", "[shard_move]")
{
	ShardMove move;
	CHECK_FALSE(move.End(0));
	CHECK_FALSE(move.IsTo(Shard));

	move.Order(MakeOrder(5, Shard));
	move.Order(MakeOrder(6, OtherShard));
	CHECK_FALSE(move.IsTo(Shard));
	CHECK(move.IsTo(OtherShard));
	CHECK_FALSE(move.End(5));
	REQUIRE(move.Get());
	CHECK(move.Get()->move == 6);
	CHECK(move.End(6));
	CHECK_FALSE(move.Get());
	CHECK_FALSE(move.End(6));
}

TEST_CASE("A change of the shard belongs to the order it began with", "[shard_move]")
{
	ShardMove move;
	move.Order(MakeOrder(5, Shard, MoveKind::Now));
	CHECK(move.IsOrdered());
	CHECK_FALSE(move.IsChangeOrdered());
	move.BeginChange();
	CHECK(move.GetChanging() == 5);
	CHECK(move.IsChangeOrdered());

	SECTION("also if that is replaced meanwhile")
	{
		move.Order(MakeOrder(6, OtherShard, MoveKind::Now));
		CHECK(move.GetChanging() == 5);
		CHECK_FALSE(move.IsChangeOrdered());
		CHECK_FALSE(move.End(move.GetChanging()));
		CHECK(move.IsTo(OtherShard));
	}
	SECTION("and is nobody's once the order is taken back")
	{
		move.Reset();
		CHECK_FALSE(move.IsChangeOrdered());
		CHECK_FALSE(move.End(move.GetChanging()));
	}
	SECTION("and placement's own orders are not those of a game master")
	{
		move.Order(MakeOrder(7, Shard, MoveKind::Forced));
		move.BeginChange();
		CHECK_FALSE(move.IsOrdered());
		CHECK_FALSE(move.IsChangeOrdered());
	}
}

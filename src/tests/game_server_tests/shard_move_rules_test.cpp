// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_server/shard_move_rules.h"

using namespace mmo;

namespace
{
	constexpr GameTime Now = constants::OneHour;

	ShardMoveState Idle()
	{
		ShardMoveState state;
		state.alive = true;
		return state;
	}
}

TEST_CASE("An idle character may change shards", "[shard_move]")
{
	CHECK(CanChangeShard(Idle(), Now));
}

TEST_CASE("Whatever a character is busy with keeps it in its shard", "[shard_move]")
{
	ShardMoveState state = Idle();
	SECTION("death") { state.alive = false; }
	SECTION("combat") { state.inCombat = true; }
	SECTION("trade") { state.trading = true; }
	SECTION("loot") { state.looting = true; }
	SECTION("cutscene") { state.inCutscene = true; }
	SECTION("mail") { state.mailPending = true; }
	CHECK_FALSE(CanChangeShard(state, Now));
}

TEST_CASE("A recent conversation keeps a character in its shard", "[shard_move]")
{
	ShardMoveState state = Idle();
	state.npcInRange = true;
	state.lastNpcInteraction = Now - 29 * constants::OneSecond;
	CHECK_FALSE(CanChangeShard(state, Now));

	SECTION("until the character walks away")
	{
		state.npcInRange = false;
		CHECK(CanChangeShard(state, Now));
	}
	SECTION("until it is over")
	{
		state.lastNpcInteraction = Now - 30 * constants::OneSecond;
		CHECK(CanChangeShard(state, Now));
	}
}

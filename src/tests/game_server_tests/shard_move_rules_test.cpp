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
	SECTION("taking something out of a mail") { state.mailAnswerPending = true; }
	CHECK_FALSE(CanChangeShard(state, Now));
	CHECK_FALSE(CanChangeShardSeamlessly(state, Now));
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

TEST_CASE("Some things only a loading screen may interrupt", "[shard_move]")
{
	ShardMoveState state = Idle();
	CHECK(CanChangeShardSeamlessly(state, Now));
	SECTION("a spell") { state.casting = true; }
	SECTION("a jump") { state.airborne = true; }
	SECTION("a charge") { state.movedByServer = true; }
	SECTION("an escort") { state.escorting = true; }
	SECTION("taming a pet") { state.petPending = true; }
	SECTION("a summon") { state.hasTimedSummon = true; }
	CHECK_FALSE(CanChangeShardSeamlessly(state, Now));
	CHECK(CanChangeShard(state, Now));
}

TEST_CASE("A forced move interrupts whatever a character is busy with", "[shard_move]")
{
	ShardMoveState state;
	state.inCombat = true;
	state.trading = true;
	state.looting = true;
	state.inCutscene = true;
	state.casting = true;
	state.escorting = true;
	state.hasTimedSummon = true;
	state.npcInRange = true;
	state.lastNpcInteraction = Now;
	CHECK(DecideForcedMove(state, 0) == ForcedMove::Go);
	CHECK_FALSE(MustStayInShard(state));
}

TEST_CASE("A forced move lets a character land first, but not forever", "[shard_move]")
{
	ShardMoveState state = Idle();
	SECTION("falling or gliding") { state.airborne = true; }
	SECTION("charging or being knocked back") { state.movedByServer = true; }
	CHECK(DecideForcedMove(state, 0) == ForcedMove::Wait);
	CHECK(DecideForcedMove(state, 30 * constants::OneSecond - 1) == ForcedMove::Wait);
	CHECK(DecideForcedMove(state, 30 * constants::OneSecond) == ForcedMove::ShowLoadingScreen);
	CHECK_FALSE(MustStayInShard(state));
}

TEST_CASE("Nothing moves a character whose items or pet are on their way", "[shard_move]")
{
	ShardMoveState state = Idle();
	SECTION("a mail") { state.mailPending = true; }
	SECTION("something out of a mail") { state.mailAnswerPending = true; }
	SECTION("a tamed pet") { state.petPending = true; }
	state.airborne = true;
	CHECK(DecideForcedMove(state, constants::OneHour) == ForcedMove::Wait);
	CHECK(MustStayInShard(state));
}

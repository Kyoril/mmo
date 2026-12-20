// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The rules of the dynamic respawn without a world around them: how fast a spawn point replaces its
// creatures for a given crowd, and which of them it replaces before their corpse is gone.

#include "catch.hpp"

#include "game_server/world/player_density_grid.h"
#include "game_server/world/respawn_pace.h"
#include "game_server/world/respawn_queue.h"

#include <limits>

using namespace mmo;

namespace
{
	constexpr GameTime Delay = 30000;
	constexpr GameTime Died = 1000;

	const RespawnPace Quiet = GetRespawnPace(1);
	const RespawnPace Crowd = GetRespawnPace(10);
	const RespawnPace BigCrowd = GetRespawnPace(20);
}

TEST_CASE("The respawn delay shrinks with the number of players", "[respawn][pace]")
{
	const auto delayFor = [](const uint32 players, const GameTime base) { return GetRespawnDelay(base, GetRespawnPace(players)); };

	CHECK(delayFor(0, Delay) == 30000);
	CHECK(delayFor(5, Delay) == 30000);
	CHECK(delayFor(6, Delay) == 15000);
	CHECK(delayFor(9, Delay) == 15000);
	CHECK(delayFor(10, Delay) == 7500);
	CHECK(delayFor(19, Delay) == 7500);
	CHECK(delayFor(20, Delay) == 5000);
	CHECK(delayFor(500, 120000) == 12000);

	// The floor never makes a point slower than authored
	CHECK(delayFor(20, 2000) == 2000);
	CHECK(delayFor(20, 0) == 0);

	CHECK_FALSE(GetRespawnPace(5).fromDeath);
	CHECK(GetRespawnPace(6).fromDeath);
}

TEST_CASE("Without a crowd the delay starts when the corpse is gone", "[respawn][queue]")
{
	RespawnQueue queue;
	queue.OnKilled(1, Died);
	CHECK(queue.HasVacancies());
	CHECK_FALSE(queue.GetNextDue(Delay, Quiet));
	CHECK(queue.TakeDue(Died + 10 * Delay, Delay, Quiet) == 0);

	const GameTime removed = Died + 180000;
	queue.OnRemoved(1, removed);
	CHECK(queue.GetNextDue(Delay, Quiet) == removed + Delay);
	CHECK(queue.TakeDue(removed + Delay - 1, Delay, Quiet) == 0);
	CHECK(queue.TakeDue(removed + Delay, Delay, Quiet) == 1);
	CHECK_FALSE(queue.HasVacancies());
}

TEST_CASE("In a crowd a creature is replaced while its corpse is still around", "[respawn][queue]")
{
	RespawnQueue queue;
	queue.OnKilled(1, Died);
	CHECK(queue.GetNextDue(Delay, Crowd) == Died + 7500);
	CHECK(queue.TakeDue(Died + 7499, Delay, Crowd) == 0);
	CHECK(queue.TakeDue(Died + 7500, Delay, Crowd) == 1);
	CHECK(queue.GetReplacedCorpses() == std::vector<uint64>{ 1 });

	// The corpse going away later must not bring a second creature
	queue.OnRemoved(1, Died + 180000);
	CHECK_FALSE(queue.HasVacancies());
	CHECK(queue.GetReplacedCorpses().empty());
}

TEST_CASE("A crowd that comes or goes changes pending respawns", "[respawn][queue]")
{
	RespawnQueue queue;
	queue.OnKilled(1, Died);

	const GameTime later = Died + 20000;
	CHECK(queue.TakeDue(later, Delay, Quiet) == 0);

	SECTION("it arrives: the wait so far counts")
	{
		CHECK(queue.TakeDue(later, Delay, Crowd) == 1);
	}

	SECTION("it leaves before the respawn: back to waiting for the corpse")
	{
		CHECK(queue.TakeDue(Died + 1000, Delay, BigCrowd) == 0);
		CHECK_FALSE(queue.GetNextDue(Delay, Quiet));
	}
}

TEST_CASE("A creature that leaves the world alive is replaced as well", "[respawn][queue]")
{
	RespawnQueue queue;
	queue.OnRemoved(1, Died);
	CHECK(queue.GetNextDue(Delay, Quiet) == Died + Delay);
	CHECK(queue.TakeDue(Died + Delay, Delay, Quiet) == 1);
	CHECK(queue.GetReplacedCorpses().empty());
}

TEST_CASE("A revived creature is never counted as missing", "[respawn][queue]")
{
	RespawnQueue queue;
	queue.OnKilled(1, Died);

	SECTION("revived before it is replaced")
	{
		queue.OnRevived(1);
		CHECK_FALSE(queue.HasVacancies());
		queue.OnKilled(1, Died + 5000);
		queue.OnKilled(1, Died + 9000);
		CHECK(queue.GetNextDue(Delay, Crowd) == Died + 9000 + 7500);
		CHECK(queue.TakeDue(Died + 2 * Delay, Delay, Crowd) == 1);
	}

	SECTION("revived after it was replaced")
	{
		REQUIRE(queue.TakeDue(Died + Delay, Delay, Crowd) == 1);
		queue.OnRevived(1);
		queue.OnKilled(1, Died + 2 * Delay);
		CHECK_FALSE(queue.HasVacancies());
		queue.OnRemoved(1, Died + 3 * Delay);
		CHECK_FALSE(queue.HasVacancies());
	}
}

TEST_CASE("Corpses nobody loots do not pile up", "[respawn][queue]")
{
	RespawnQueue queue;
	GameTime now = Died;
	for (uint64 guid = 1; guid <= RespawnQueue::MaxReplacedCorpses; ++guid)
	{
		queue.OnKilled(guid, now);
		now += 5000;
		REQUIRE(queue.TakeDue(now, Delay, BigCrowd) == 1);
	}

	queue.OnKilled(99, now);
	now += 10000;
	CHECK(queue.TakeDue(now, Delay, BigCrowd) == 0);

	queue.OnRemoved(1, now);
	CHECK(queue.TakeDue(now, Delay, BigCrowd) == 1);
}

TEST_CASE("Rebasing restarts the delay", "[respawn][queue]")
{
	RespawnQueue queue;
	queue.OnRemoved(1, Died);
	queue.Rebase(Died + 100000);
	CHECK(queue.TakeDue(Died + 100000, Delay, Quiet) == 0);
	CHECK(queue.GetNextDue(Delay, Quiet) == Died + 100000 + Delay);
}

TEST_CASE("The density grid counts players within the radius", "[respawn][density]")
{
	PlayerDensityGrid grid(80.0f);
	CHECK(grid.CountNear(Vector3::Zero, 20) == 0);

	grid.Add(Vector3(79.0f, 500.0f, 0.0f));		// height does not matter
	grid.Add(Vector3(-79.0f, 0.0f, 0.0f));		// on the other side of a cell border
	grid.Add(Vector3(0.0f, 0.0f, 80.0f));		// exactly on the radius
	grid.Add(Vector3(70.0f, 0.0f, 70.0f));		// in a neighbouring cell's reach, but too far away
	grid.Add(Vector3(5000.0f, 0.0f, -5000.0f));
	CHECK(grid.CountNear(Vector3::Zero, 20) == 3);
	CHECK(grid.CountNear(Vector3::Zero, 2) == 2);
	CHECK(grid.CountNear(Vector3::Zero, 0) == 0);
	CHECK(grid.CountNear(Vector3(5000.0f, 0.0f, -5000.0f), 20) == 1);

	grid.Clear();
	CHECK(grid.CountNear(Vector3::Zero, 20) == 0);
	grid.Clear();
	grid.Add(Vector3::Zero);
	CHECK(grid.CountNear(Vector3::Zero, 20) == 1);
}

TEST_CASE("The density grid survives broken positions", "[respawn][density]")
{
	PlayerDensityGrid grid(80.0f);
	const float nan = std::numeric_limits<float>::quiet_NaN();
	const float inf = std::numeric_limits<float>::infinity();
	grid.Add(Vector3(nan, 0.0f, 0.0f));
	grid.Add(Vector3(0.0f, 0.0f, inf));
	grid.Add(Vector3(1e30f, 0.0f, -1e30f));
	CHECK(grid.CountNear(Vector3::Zero, 20) == 0);
	CHECK(grid.CountNear(Vector3(nan, 0.0f, 0.0f), 20) == 0);
}

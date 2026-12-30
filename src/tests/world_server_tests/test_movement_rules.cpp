// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_server/movement_rules.h"

#include "catch.hpp"

#include <limits>

using namespace mmo;

TEST_CASE("A client cannot give itself movement flags of the server", "[movement_rules]")
{
	MovementInfo known;
	known.movementFlags = movement_flags::SlowFall;

	MovementInfo info;
	info.movementFlags = movement_flags::Forward | movement_flags::Flying | movement_flags::CanFly | movement_flags::WaterWalking;
	SanitizeClientMovement(info, known);
	CHECK(info.movementFlags == (movement_flags::Forward | movement_flags::SlowFall));

	// What a client may set stays
	info.movementFlags = movement_flags::Swimming | movement_flags::Ascending | movement_flags::Rooted | movement_flags::SlowFall;
	const uint32 allowed = info.movementFlags;
	SanitizeClientMovement(info, known);
	CHECK(info.movementFlags == allowed);
}

TEST_CASE("Numbers that are none do not get into the movement", "[movement_rules]")
{
	MovementInfo known;
	known.facing = Radian(1.5f);

	MovementInfo info;
	info.facing = Radian(std::numeric_limits<float>::quiet_NaN());
	info.pitch = Radian(std::numeric_limits<float>::infinity());
	info.jumpVelocity = Vector3(0.0f, std::numeric_limits<float>::infinity(), 0.0f);
	SanitizeClientMovement(info, known);

	CHECK(info.facing.GetValueRadians() == 1.5f);
	CHECK(info.pitch.GetValueRadians() == 0.0f);
	CHECK(info.jumpVelocity.y == 0.0f);
}

TEST_CASE("A teleport takes nobody swimming to the new place", "[movement_rules]")
{
	// A swimmer on its way up and forward
	MovementInfo info;
	info.movementFlags = movement_flags::Swimming | movement_flags::Ascending | movement_flags::Forward | movement_flags::TurnLeft |
		movement_flags::WalkMode;
	info.position = Vector3(95.0f, 4.3f, 474.0f);
	info.facing = Radian(1.5f);
	info.pitch = Radian(0.4f);

	const MovementInfo arrival = MakeTeleportArrival(info);

	// Whether there is water is for the client to find out, which then sends MoveStartSwim. What stays is
	// the falling and the mode of walking.
	CHECK(arrival.movementFlags == (movement_flags::Falling | movement_flags::WalkMode));
	CHECK(arrival.pitch.GetValueRadians() == 0.0f);
	CHECK(arrival.position == info.position);
	CHECK(arrival.facing.GetValueRadians() == 1.5f);
}

TEST_CASE("The travel budget never complains about an honest player", "[movement_rules]")
{
	constexpr float speed = 7.0f;
	TravelBudget budget;
	GameTime now = 100'000;
	budget.Refill(now);

	SECTION("Running for minutes")
	{
		for (int i = 0; i < 600; ++i)
		{
			now += 500;
			REQUIRE(budget.Spend(speed * 0.5f, speed, now));
		}
	}

	SECTION("A connection that hangs for seconds and then delivers everything at once")
	{
		for (int round = 0; round < 10; ++round)
		{
			now += 9'000;
			for (int i = 0; i < 18; ++i)
			{
				REQUIRE(budget.Spend(speed * 0.5f, speed, now));
			}
		}
	}

	SECTION("A sprint ends while its last packets are still on their way")
	{
		for (int i = 0; i < 20; ++i)
		{
			now += 500;
			REQUIRE(budget.Spend(speed * 0.5f * 1.6f, speed * 1.6f, now));
		}
		for (int i = 0; i < 6; ++i)
		{
			REQUIRE(budget.Spend(speed * 0.5f * 1.6f, speed, now));
		}
	}

	SECTION("Even the longest outage counts once at most")
	{
		now += 40'000;
		int violations = 0;
		for (int i = 0; i < 80; ++i)
		{
			violations += budget.Spend(speed * 0.5f, speed, now) ? 0 : 1;
		}
		CHECK(violations == 1);

		for (int i = 0; i < 100; ++i)
		{
			now += 500;
			violations += budget.Spend(speed * 0.5f, speed, now) ? 0 : 1;
		}
		CHECK(violations == 1);
	}
}

TEST_CASE("The travel budget finds whoever is too fast for long", "[movement_rules]")
{
	constexpr float speed = 7.0f;
	TravelBudget budget;
	GameTime now = 100'000;
	budget.Refill(now);

	// Twice the speed, for a minute. The kick needs five violations within ten seconds.
	int violations = 0;
	for (int i = 0; i < 120; ++i)
	{
		now += 500;
		violations += budget.Spend(speed * 2.0f * 0.5f, speed, now) ? 0 : 1;
	}
	CHECK(violations >= 20);
}

TEST_CASE("The travel budget counts a jump across the map", "[movement_rules]")
{
	TravelBudget budget;
	budget.Refill(1'000);
	CHECK_FALSE(budget.Spend(500.0f, 7.0f, 1'500));

	// After the server has moved the character everything is fine again
	budget.Refill(1'600);
	CHECK(budget.Spend(3.0f, 7.0f, 1'700));
}

TEST_CASE("An area trigger fires once per visit", "[movement_rules]")
{
	AreaTriggerPresence presence;
	CHECK(presence.Enter(4));
	CHECK_FALSE(presence.Enter(4));
	CHECK(presence.Enter(5));

	CHECK(presence.Leave(4));
	CHECK_FALSE(presence.Leave(4));
	CHECK(presence.Enter(4));

	// Loading a map puts the client outside of everything
	presence.Clear();
	CHECK(presence.Enter(4));
	CHECK(presence.Enter(5));
}

TEST_CASE("A swimmer is measured with its swim speed", "[movement_rules]")
{
	// A bonus makes swimming faster than running, which must not count as cheating
	constexpr uint32 swimming = movement_flags::Swimming | movement_flags::Forward;
	constexpr uint32 running = movement_flags::Forward;
	const MoveSpeeds fast{ 7.0f, 4.5f, 12.0f, 6.0f };
	const MoveSpeeds normal{ 7.0f, 4.5f, 4.75f, 2.5f };
	CHECK(GetFastestMoveSpeed(swimming, swimming, fast) == 12.0f);
	CHECK(GetFastestMoveSpeed(swimming, swimming, normal) == 4.75f);
	CHECK(GetFastestMoveSpeed(running, running, fast) == 7.0f);
	CHECK(GetFastestMoveSpeed(running, swimming, normal) == 7.0f);
	CHECK(GetFastestMoveSpeed(swimming, running, fast) == 12.0f);
}

TEST_CASE("Pressing back after moving sideways is not cheating", "[movement_rules]")
{
	constexpr uint32 back = movement_flags::Backward;
	const MoveSpeeds speeds{ 7.0f, 4.5f, 4.75f, 2.5f };
	CHECK(GetFastestMoveSpeed(movement_flags::Swimming | movement_flags::StrafeLeft,
		movement_flags::Swimming | movement_flags::StrafeLeft | back, speeds) == 4.75f);
	CHECK(GetFastestMoveSpeed(movement_flags::StrafeLeft, movement_flags::StrafeLeft | back, speeds) == 7.0f);

	// Going backwards all the time still has the lower limit
	CHECK(GetFastestMoveSpeed(back, back, speeds) == 4.5f);
	CHECK(GetFastestMoveSpeed(movement_flags::Swimming | back, movement_flags::Swimming | back, speeds) == 2.5f);
}

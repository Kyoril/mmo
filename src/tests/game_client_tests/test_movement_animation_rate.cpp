// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Movement clips play faster or slower with the unit's speed, so the feet keep pace with the ground.

#include "catch.hpp"

#include <limits>

#include "game_client/animation/movement_animation_rate.h"

using namespace mmo;

TEST_CASE("Movement clips follow the unit's speed", "[movement_animation_rate]")
{
	CHECK(GetMovementAnimationRate(7.0f, movement_type::Run) == Approx(1.0f));
	CHECK(GetMovementAnimationRate(7.0f * 1.35f, movement_type::Run) == Approx(1.35f));
	CHECK(GetMovementAnimationRate(3.5f, movement_type::Run) == Approx(0.5f));
	CHECK(GetMovementAnimationRate(2.5f, movement_type::Walk) == Approx(1.0f));
}

TEST_CASE("Extreme and invalid speeds keep the movement clips playable", "[movement_animation_rate]")
{
	CHECK(GetMovementAnimationRate(100.0f, movement_type::Run) == Approx(MaxMovementAnimationRate));
	CHECK(GetMovementAnimationRate(0.1f, movement_type::Run) == Approx(MinMovementAnimationRate));
	CHECK(GetMovementAnimationRate(0.0f, movement_type::Run) == Approx(1.0f));
	CHECK(GetMovementAnimationRate(std::numeric_limits<float>::quiet_NaN(), movement_type::Run) == Approx(1.0f));
}

TEST_CASE("The animated movement type matches the speed the unit moves at", "[movement_animation_rate]")
{
	using namespace movement_flags;

	CHECK(GetAnimatedMovementType(Forward, false, false) == movement_type::Run);
	CHECK(GetAnimatedMovementType(Forward | WalkMode, false, false) == movement_type::Walk);
	CHECK(GetAnimatedMovementType(Backward, false, false) == movement_type::Backwards);
	CHECK(GetAnimatedMovementType(Backward | WalkMode, false, false) == movement_type::Backwards);
	CHECK(GetAnimatedMovementType(Forward, true, false) == movement_type::Swim);
	CHECK(GetAnimatedMovementType(Backward, true, false) == movement_type::SwimBackwards);

	// A server path always leads forward.
	CHECK(GetAnimatedMovementType(Backward, false, true) == movement_type::Run);
}

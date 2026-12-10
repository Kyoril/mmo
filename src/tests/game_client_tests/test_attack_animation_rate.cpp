// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <limits>

#include "game_client/animation/attack_animation_rate.h"

using namespace mmo;

TEST_CASE("Attack swings play as much faster or slower as the unit attacks", "[attack_animation_rate]")
{
	CHECK(GetAttackAnimationRate(1.0f) == Approx(1.0f));
	CHECK(GetAttackAnimationRate(1.3f) == Approx(1.3f));
	CHECK(GetAttackAnimationRate(0.85f) == Approx(0.85f));
}

TEST_CASE("Extreme attack speeds keep the swing animation readable", "[attack_animation_rate]")
{
	CHECK(GetAttackAnimationRate(0.1f) == Approx(MinAttackAnimationRate));
	CHECK(GetAttackAnimationRate(1000.0f) == Approx(MaxAttackAnimationRate));
}

TEST_CASE("An unset or invalid attack speed plays the swing at normal speed", "[attack_animation_rate]")
{
	CHECK(GetAttackAnimationRate(0.0f) == 1.0f);
	CHECK(GetAttackAnimationRate(-1.0f) == 1.0f);
	CHECK(GetAttackAnimationRate(std::numeric_limits<float>::quiet_NaN()) == 1.0f);
}

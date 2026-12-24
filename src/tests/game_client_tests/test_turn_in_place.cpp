// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/turn_in_place.h"

using namespace mmo;

TEST_CASE("A creature turns on the spot along the shorter way", "[turn_in_place]")
{
	// From just left of zero to just right of it: across zero, not once around
	Radian facing(6.0f);
	const Radian target(0.6f);
	bool finished = false;

	facing = AdvanceTurnInPlace(facing, target, 0.05f, finished);
	CHECK_FALSE(finished);
	CHECK(facing.GetValueRadians() == Approx(6.26f));

	for (int frame = 0; frame < 10 && !finished; ++frame)
	{
		facing = AdvanceTurnInPlace(facing, target, 0.05f, finished);
	}
	CHECK(finished);
	CHECK(facing.GetValueRadians() == Approx(0.6f));
}

TEST_CASE("A turn on the spot ends exactly at its target", "[turn_in_place]")
{
	bool finished = false;
	CHECK(AdvanceTurnInPlace(Radian(1.0f), Radian(1.05f), 1.0f, finished).GetValueRadians() == Approx(1.05f));
	CHECK(finished);

	CHECK(AdvanceTurnInPlace(Radian(1.0f), Radian(3.0f), 0.0f, finished).GetValueRadians() == Approx(1.0f));
	CHECK_FALSE(finished);
}

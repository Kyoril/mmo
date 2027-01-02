// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "deferred_shading/shadow_window.h"

using namespace mmo;

TEST_CASE("A shadow window serves views until they leave its margin", "[shadow_window]")
{
	const ShadowWindow map { Vector3(10.0f, 20.0f, 30.0f), 120.0f, 420.0f };
	const auto needed = [](const float x, const float y, const float z)
	{
		return ShadowWindow { Vector3(x, y, z), 100.0f, 400.0f };
	};

	CHECK(map.Contains(needed(10.0f, 20.0f, 30.0f)));
	CHECK(map.Contains(needed(29.0f, 1.0f, 30.0f)));

	// Sideways
	CHECK_FALSE(map.Contains(needed(31.0f, 20.0f, 30.0f)));
	CHECK_FALSE(map.Contains(needed(10.0f, -1.0f, 30.0f)));

	// Away from the light receivers would leave the far plane, toward it casters would be missing
	CHECK(map.Contains(needed(10.0f, 20.0f, 49.0f)));
	CHECK_FALSE(map.Contains(needed(10.0f, 20.0f, 51.0f)));
	CHECK(map.Contains(needed(10.0f, 20.0f, 11.0f)));
	CHECK_FALSE(map.Contains(needed(10.0f, 20.0f, 9.0f)));

	// A wider view needs a new map
	CHECK_FALSE(map.Contains(ShadowWindow { Vector3(10.0f, 20.0f, 30.0f), 121.0f, 400.0f }));
}

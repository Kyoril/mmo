// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "deferred_shading/ambient_hemisphere.h"

using namespace mmo;

namespace
{
	const Vector3 falwynNoon(0.046f, 0.053f, 0.062f);

	void RequireEqual(const Vector3& actual, const Vector3& expected)
	{
		REQUIRE(actual.x == Approx(expected.x));
		REQUIRE(actual.y == Approx(expected.y));
		REQUIRE(actual.z == Approx(expected.z));
	}
}

TEST_CASE("A vertical surface receives exactly the ambient colour", "[ambient_hemisphere]")
{
	RequireEqual(ambient_hemisphere::Evaluate(falwynNoon, 0.0f), falwynNoon);
}

TEST_CASE("Surfaces facing up get more and cooler ambient, facing down less and warmer", "[ambient_hemisphere]")
{
	RequireEqual(ambient_hemisphere::Evaluate(falwynNoon, 1.0f),
		Vector3(falwynNoon.x * 1.10f, falwynNoon.y * 1.18f, falwynNoon.z * 1.35f));
	RequireEqual(ambient_hemisphere::Evaluate(falwynNoon, -1.0f),
		Vector3(falwynNoon.x * 0.90f, falwynNoon.y * 0.82f, falwynNoon.z * 0.65f));
}

TEST_CASE("The hemisphere is neutral on average", "[ambient_hemisphere]")
{
	const Vector3 up = ambient_hemisphere::Evaluate(falwynNoon, 0.6f);
	const Vector3 down = ambient_hemisphere::Evaluate(falwynNoon, -0.6f);
	RequireEqual(up + down, falwynNoon * 2.0f);
}

TEST_CASE("Normals outside the unit range are clamped", "[ambient_hemisphere]")
{
	// A sky pixel's G-buffer normal decodes to (-1, -1, -1) and an undersampled one can exceed 1.
	RequireEqual(ambient_hemisphere::Evaluate(falwynNoon, 5.0f), ambient_hemisphere::Evaluate(falwynNoon, 1.0f));
	RequireEqual(ambient_hemisphere::Evaluate(falwynNoon, -5.0f), ambient_hemisphere::Evaluate(falwynNoon, -1.0f));
}

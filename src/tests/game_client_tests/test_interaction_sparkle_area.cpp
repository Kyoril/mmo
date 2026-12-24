// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Where usable objects and lootable bodies sparkle: around the object, whatever its size, and flat
// over a body on the ground.

#include "catch.hpp"

#include "game_client/interaction_sparkle_area.h"

using namespace mmo;

TEST_CASE("the sparkle surrounds an object from its bottom to its top", "[sparkles]")
{
	const InteractionSparkleArea area = GetObjectSparkleArea(AABB(Vector3(-0.2f, -0.1f, -0.6f), Vector3(1.0f, 0.9f, 0.6f)));
	CHECK(area.base.x == Approx(0.4f));
	CHECK(area.base.y == Approx(-0.1f));
	CHECK(area.base.z == Approx(0.0f));
	CHECK(area.radius > 0.6f);
	CHECK(area.radius < 0.8f);
	CHECK(area.height == Approx(1.0f));
}

TEST_CASE("the sparkle stays visible on a herb and does not fill the screen on a gate", "[sparkles]")
{
	const InteractionSparkleArea herb = GetObjectSparkleArea(AABB(Vector3(-0.05f, 0.0f, -0.05f), Vector3(0.05f, 0.1f, 0.05f)));
	CHECK(herb.radius >= 0.3f);
	CHECK(herb.height >= 0.3f);

	const InteractionSparkleArea gate = GetObjectSparkleArea(AABB(Vector3(-6.0f, 0.0f, -1.0f), Vector3(6.0f, 9.0f, 1.0f)));
	CHECK(gate.radius <= 2.0f);
	CHECK(gate.height <= 2.5f);

	CHECK(GetSparkleDensity(gate) > GetSparkleDensity(herb));
	CHECK(GetSparkleDensity(gate) <= 3.0f);
}

TEST_CASE("a body sparkles close to the ground and as wide as it is tall", "[sparkles]")
{
	const InteractionSparkleArea area = GetCorpseSparkleArea(AABB(Vector3(-0.3f, 0.0f, -0.2f), Vector3(0.3f, 1.8f, 0.2f)));
	CHECK(area.base.y == Approx(0.0f));
	CHECK(area.height < 0.5f);
	CHECK(area.radius == Approx(0.81f));
}

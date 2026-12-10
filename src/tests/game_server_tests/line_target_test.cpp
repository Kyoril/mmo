// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_server/spells/spell_target_resolver.h"
#include "math/math_utils.h"

#include <vector>

using namespace mmo;

namespace
{
	/// Facing along +X in the engine's facing convention.
	Radian FacingPlusX()
	{
		return DirectionToFacing(Vector3(1.0f, 0.0f, 0.0f));
	}
}

TEST_CASE("IsInPlanarLine accepts points inside the rectangle", "[spell][line_target]")
{
	const Vector3 origin(0.0f, 0.0f, 0.0f);
	const Radian facing = FacingPlusX();

	CHECK(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(3.0f, 0.0f, 0.0f)));
	CHECK(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(7.5f, 0.0f, 0.9f)));
	CHECK(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(7.5f, 0.0f, -0.9f)));
}

TEST_CASE("IsInPlanarLine rejects points outside the rectangle", "[spell][line_target]")
{
	const Vector3 origin(0.0f, 0.0f, 0.0f);
	const Radian facing = FacingPlusX();

	CHECK_FALSE(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(8.5f, 0.0f, 0.0f)));
	CHECK_FALSE(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(4.0f, 0.0f, 1.2f)));
	CHECK_FALSE(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(4.0f, 0.0f, -1.2f)));
	CHECK_FALSE(IsInPlanarLine(origin, facing, 8.0f, 2.0f, Vector3(-1.0f, 0.0f, 0.0f)));
}

TEST_CASE("IsInPlanarLine ignores height and follows the facing", "[spell][line_target]")
{
	const Vector3 origin(10.0f, 2.0f, -5.0f);

	CHECK(IsInPlanarLine(origin, FacingPlusX(), 8.0f, 2.0f, Vector3(13.0f, 40.0f, -5.0f)));

	const float facings[] = { 0.0f, 1.0f, Pi * 0.5f, Pi, 4.0f };
	for (const float facing : facings)
	{
		const Vector3 forward = FacingToDirection(Radian(facing));
		CHECK(IsInPlanarLine(origin, Radian(facing), 8.0f, 2.0f, origin + forward * 5.0f));
		CHECK_FALSE(IsInPlanarLine(origin, Radian(facing), 8.0f, 2.0f, origin - forward * 5.0f));
	}
}

TEST_CASE("SelectNearestAlongLine keeps the candidates nearest the caster", "[spell][line_target]")
{
	const std::vector<float> along = { 6.0f, 2.0f, 7.5f, 4.0f };

	const std::vector<size_t> capped = SelectNearestAlongLine(along, 2);
	REQUIRE(capped.size() == 2);
	CHECK(along[capped[0]] == 2.0f);
	CHECK(along[capped[1]] == 4.0f);

	CHECK(SelectNearestAlongLine(along, 0).size() == 4);
	CHECK(SelectNearestAlongLine(along, 9).size() == 4);
}

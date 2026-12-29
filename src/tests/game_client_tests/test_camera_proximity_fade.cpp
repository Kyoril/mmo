// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_client/camera_proximity_fade.h"

using namespace mmo;

namespace
{
	/// Bounds of the shipped human: arms stretched out to the sides, looking along z.
	const AABB s_human(Vector3(-0.69f, 0.0f, -0.35f), Vector3(0.69f, 2.17f, 0.27f));

	/// Bounds of the shipped wolf.
	const AABB s_wolf(Vector3(-0.41f, 0.0f, -1.24f), Vector3(0.41f, 1.47f, 1.16f));
}

TEST_CASE("The gap between camera and figure follows the body", "[camera_proximity_fade]")
{
	CHECK(CameraProximityFade::GetGap(s_human, Vector3::UnitScale, Vector3(0.0f, 1.6f, 0.0f)) == 0.0f);
	CHECK(CameraProximityFade::GetGap(s_human, Vector3::UnitScale, Vector3(0.0f, 1.6f, -1.35f)) == Approx(1.0f));
	CHECK(CameraProximityFade::GetGap(s_human, Vector3::UnitScale, Vector3(0.0f, 3.17f, 0.0f)) == Approx(1.0f));

	// Where only the stretched arms of the bind pose are is free space
	CHECK(CameraProximityFade::GetGap(s_human, Vector3::UnitScale, Vector3(1.31f, 1.6f, 0.0f)) == Approx(1.0f));

	// An animal is long, not wide
	CHECK(CameraProximityFade::GetGap(s_wolf, Vector3::UnitScale, Vector3(0.0f, 1.0f, 1.1f)) == 0.0f);
	CHECK(CameraProximityFade::GetGap(s_wolf, Vector3::UnitScale, Vector3(1.41f, 1.0f, 0.0f)) == Approx(1.0f));

	// Big enemies are kept at the same distance from their surface
	const Vector3 huge(3.0f, 3.0f, 3.0f);
	CHECK(CameraProximityFade::GetGap(s_human, huge, Vector3(0.0f, 5.0f, -1.0f)) == 0.0f);
	CHECK(CameraProximityFade::GetGap(s_human, huge, Vector3(0.0f, 5.0f, -2.05f)) == Approx(1.0f));
}

TEST_CASE("A figure fades out in front of the camera and comes back", "[camera_proximity_fade]")
{
	CameraProximityFade fade;
	fade.Update(5.0f, 1.0f);
	CHECK(fade.GetOpacity() == 1.0f);

	SECTION("a camera that trembles at the threshold does not make it flicker")
	{
		constexpr float between = (CameraProximityFade::HideGap + CameraProximityFade::ShowGap) * 0.5f;
		fade.Update(between, 1.0f);
		CHECK(fade.GetOpacity() == 1.0f);
		fade.Update(CameraProximityFade::HideGap - 0.01f, 1.0f);
		CHECK(fade.GetOpacity() == 0.0f);
		fade.Update(between, 1.0f);
		CHECK(fade.GetOpacity() == 0.0f);
		fade.Update(CameraProximityFade::ShowGap, 1.0f);
		CHECK(fade.GetOpacity() == 1.0f);
	}

	SECTION("a jump of the camera takes a moment")
	{
		fade.Update(0.1f, CameraProximityFade::FadeSeconds * 0.5f);
		CHECK(fade.GetOpacity() == Approx(0.5f));
		fade.Update(0.1f, CameraProximityFade::FadeSeconds * 0.6f);
		CHECK(fade.GetOpacity() == 0.0f);

		fade.Update(5.0f, CameraProximityFade::FadeSeconds * 0.5f);
		CHECK(fade.GetOpacity() == Approx(0.5f));
	}

	SECTION("a camera inside the body never sees it")
	{
		fade.Update(0.0f, 0.001f);
		CHECK(fade.GetOpacity() == 0.0f);

		fade.Update(0.1f, 0.001f);
		CHECK(fade.GetOpacity() == 0.0f);
	}
}

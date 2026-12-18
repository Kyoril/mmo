// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "scene_graph/preview_lighting.h"

using namespace mmo;

TEST_CASE("The preview light stays on the camera's side of the model", "[preview_lighting]")
{
	for (const float yaw : { 0.0f, 90.0f, -120.0f, 180.0f })
	{
		const Quaternion orientation(Degree(yaw), Vector3::UnitY);
		const Vector3 toCamera = orientation * Vector3::UnitZ;
		const Vector3 toLight = preview_lighting::GetDirectionToKeyLight(orientation);

		CHECK(toLight.GetLength() == Approx(1.0f));
		CHECK(toLight.Dot(toCamera) > 0.7f);
		CHECK(toLight.y > 0.3f);
	}
}

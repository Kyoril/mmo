// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "deferred_shading/fog_ray.h"

#include <algorithm>
#include <cmath>

using namespace mmo;

TEST_CASE("Fog rays do not depend on the camera position", "[volumetric_fog]")
{
	// The client's view: near plane 1 cm, far plane 2.9 km, 60 degrees, looking along -Z turned by 25 degrees.
	constexpr float nearClip = 0.01f;
	constexpr float farClip = 2933.33f;
	const float scale = 1.0f / std::tan(3.14159265f / 6.0f);
	const float aspect = 16.0f / 9.0f;
	const Matrix4 projection(
		scale / aspect, 0.0f, 0.0f, 0.0f,
		0.0f, scale, 0.0f, 0.0f,
		0.0f, 0.0f, farClip / (nearClip - farClip), nearClip * farClip / (nearClip - farClip),
		0.0f, 0.0f, -1.0f, 0.0f);

	const float yaw = 25.0f * 3.14159265f / 180.0f;
	const Vector3 right(std::cos(yaw), 0.0f, std::sin(yaw));
	const Vector3 up(0.0f, 1.0f, 0.0f);
	const Vector3 back(-std::sin(yaw), 0.0f, std::cos(yaw));

	float worst = 0.0f;
	for (int step = 0; step < 64; ++step)
	{
		const Vector3 position(38.0f + 0.0085f * static_cast<float>(step), 5.5f, 407.0f - 0.018f * static_cast<float>(step));
		const Matrix4 view(
			right.x, right.y, right.z, -right.Dot(position),
			up.x, up.y, up.z, -up.Dot(position),
			back.x, back.y, back.z, -back.Dot(position),
			0.0f, 0.0f, 0.0f, 1.0f);
		const Matrix4 rayMatrix = volumetric_fog::MakeFogRayMatrix(projection, view);

		for (const auto& [x, y] : { std::pair(0.0f, 0.0f), std::pair(-1.0f, 1.0f), std::pair(0.7f, -0.4f) })
		{
			const Vector3 expected = (right * (x * aspect / scale) + up * (y / scale) - back).NormalizedCopy();
			worst = std::max(worst, (volumetric_fog::FogWorldRay(rayMatrix, x, y) - expected).GetLength());
		}
	}

	// A twentieth of a pixel at 1080p; the full inverse was off by up to several pixels.
	CHECK(worst < 5.0e-5f);
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "deferred_shading/light_beam_math.h"
#include "deferred_shading/light_beam_pattern.h"

#include <algorithm>
#include <cmath>

using namespace mmo;

namespace
{
	/// Direction toward the sun on the path SkyComponent moves it along: 0 = overhead, 90 = setting.
	Vector3 towardSunOnSkyPath(const float degreesFromNoon)
	{
		const float angle = degreesFromNoon * 3.14159265f / 180.0f;
		return Vector3(std::sin(angle), std::cos(angle), 0.3f).NormalizedCopy();
	}

	/// Pattern coordinate of a world position, the way the shaders compute it.
	void patternCoordinate(const light_beams::Projection& projection, const int level, const Vector3& world, const Vector3& camera, float& outU, float& outV)
	{
		const Vector3 relative = world - camera;
		const Vector4& u = projection.rowU[level];
		const Vector4& v = projection.rowV[level];
		outU = u.x * relative.x + u.y * relative.y + u.z * relative.z + u.w;
		outV = v.x * relative.x + v.y * relative.y + v.z * relative.z + v.w;
	}

	/// Distance of two pattern coordinates on the repeating texture.
	float wrappedDistance(const float a, const float b)
	{
		const float d = a - b;
		return std::abs(d - std::round(d));
	}

	/// Thinnest and thickest cross-section of a gap one pattern unit wide, in beam widths.
	void beamThickness(const light_beams::Projection& projection, const int level, const Vector3& towardSun, const float beamWidth, float& outThin, float& outThick)
	{
		// Two axes across the beam
		const Vector3 side = towardSun.Cross(Vector3(0.0f, 0.0f, 1.0f)).NormalizedCopy();
		const Vector3 across = towardSun.Cross(side);
		const Vector4& u = projection.rowU[level];
		const Vector4& v = projection.rowV[level];
		const float scale = light_beams::PatternTileWidths * beamWidth;
		const float a = (u.x * side.x + u.y * side.y + u.z * side.z) * scale;
		const float b = (u.x * across.x + u.y * across.y + u.z * across.z) * scale;
		const float c = (v.x * side.x + v.y * side.y + v.z * side.z) * scale;
		const float d = (v.x * across.x + v.y * across.y + v.z * across.z) * scale;

		// Singular values of the map from the cross-section to the pattern
		const float trace = a * a + b * b + c * c + d * d;
		const float determinant = std::abs(a * d - b * c);
		const float root = std::sqrt(std::max(trace * trace * 0.25f - determinant * determinant, 0.0f));
		outThin = 1.0f / std::sqrt(trace * 0.5f + root);
		outThick = 1.0f / std::sqrt(std::max(trace * 0.5f - root, 1e-6f));
	}
}

TEST_CASE("A beam follows the sun's direction", "[light_beams]")
{
	const Vector3 camera(38.0f, 5.5f, 407.0f);
	const Vector3 point(52.0f, 7.0f, 391.0f);
	for (float angle = -80.0f; angle <= 80.0f; angle += 10.0f)
	{
		const Vector3 towardSun = towardSunOnSkyPath(angle);
		const light_beams::Projection projection = light_beams::ComputeProjection(towardSun, camera, 1.5f);
		for (int level = 0; level < 2; ++level)
		{
			float u0, v0, u1, v1;
			patternCoordinate(projection, level, point, camera, u0, v0);
			patternCoordinate(projection, level, point + towardSun * 25.0f, camera, u1, v1);
			CHECK(u0 == Approx(u1).margin(1e-4));
			CHECK(v0 == Approx(v1).margin(1e-4));
		}
	}
}

TEST_CASE("Beams stay in the world while the camera moves", "[light_beams]")
{
	// Far from the origin, where a naive world-space lookup loses its digits
	const Vector3 point(-7421.3f, 212.4f, 9318.7f);
	const Vector3 towardSun = towardSunOnSkyPath(68.0f);
	const Vector3 firstCamera(-7400.0f, 210.0f, 9300.0f);
	const light_beams::Projection first = light_beams::ComputeProjection(towardSun, firstCamera, 1.5f);

	for (int step = 1; step < 200; ++step)
	{
		const Vector3 camera(-7400.0f - 0.02f * static_cast<float>(step), 210.0f + 0.01f * static_cast<float>(step), 9300.0f + 0.03f * static_cast<float>(step));
		const light_beams::Projection projection = light_beams::ComputeProjection(towardSun, camera, 1.5f);
		for (int level = 0; level < 2; ++level)
		{
			float u0, v0, u1, v1;
			patternCoordinate(first, level, point, firstCamera, u0, v0);
			patternCoordinate(projection, level, point, camera, u1, v1);

			// One pattern texel is 1/512; the coordinate may move by a small part of it only
			CHECK(wrappedDistance(u0, u1) < 1.0f / 5120.0f);
			CHECK(wrappedDistance(v0, v1) < 1.0f / 5120.0f);
		}
	}
}

TEST_CASE("Beams keep about their width from noon to the evening", "[light_beams]")
{
	constexpr float width = 1.5f;
	for (float angle = -78.0f; angle <= 78.0f; angle += 1.0f)
	{
		const Vector3 towardSun = towardSunOnSkyPath(angle);
		const light_beams::Projection projection = light_beams::ComputeProjection(towardSun, Vector3(0.0f, 0.0f, 0.0f), width);
		float thin, thick;
		beamThickness(projection, projection.levelBlend > 0.5f ? 1 : 0, towardSun, width, thin, thick);
		INFO("angle " << angle << " thin " << thin << " thick " << thick);
		CHECK(thin > 0.35f);
		CHECK(thick < 2.0f);
	}
}

TEST_CASE("Beams fade out at the horizon and never blow up", "[light_beams]")
{
	const Vector3 directions[] = {
		Vector3(0.0f, 1.0f, 0.0f), Vector3(1.0f, 0.0f, 0.0f), Vector3(0.0f, 0.0f, -1.0f),
		Vector3(0.7f, -0.7f, 0.1f).NormalizedCopy(), Vector3(-0.95f, 0.02f, 0.3f).NormalizedCopy(), Vector3(0.0f, 0.0f, 0.0f)
	};
	for (const Vector3& towardSun : directions)
	{
		const light_beams::Projection projection = light_beams::ComputeProjection(towardSun, Vector3(1000.0f, 50.0f, -3000.0f), 1.5f);
		for (int level = 0; level < 2; ++level)
		{
			for (const Vector4& row : { projection.rowU[level], projection.rowV[level] })
			{
				CHECK(std::isfinite(row.x));
				CHECK(std::isfinite(row.y));
				CHECK(std::isfinite(row.z));
				CHECK(std::isfinite(row.w));
			}
		}
		CHECK(projection.levelBlend >= 0.0f);
		CHECK(projection.levelBlend <= 1.0f);
		CHECK(projection.sunFade == (towardSun.y > 0.5f ? 1.0f : 0.0f));
	}
}

TEST_CASE("The sun sinking never makes beams jump", "[light_beams]")
{
	// What a point sees is level 0 with weight 1 - blend plus level 1 with weight blend. A level may only
	// be exchanged for another one while its weight is 0.
	const Vector3 camera(120.0f, 20.0f, -340.0f);
	light_beams::Projection previous = light_beams::ComputeProjection(towardSunOnSkyPath(0.0f), camera, 1.5f);
	for (float angle = 0.01f; angle < 88.0f; angle += 0.01f)
	{
		const light_beams::Projection current = light_beams::ComputeProjection(towardSunOnSkyPath(angle), camera, 1.5f);
		const auto sameScale = [](const Vector4& a, const Vector4& b) { return std::abs(a.x - b.x) <= std::abs(a.x) * 0.01f && std::abs(a.z - b.z) <= std::abs(a.z) * 0.01f; };
		if (sameScale(previous.rowU[0], current.rowU[0]) && sameScale(previous.rowV[0], current.rowV[0]))
		{
			REQUIRE(std::abs(current.levelBlend - previous.levelBlend) < 0.05f);
		}
		else
		{
			REQUIRE(previous.levelBlend > 0.95f);
			REQUIRE(current.levelBlend < 0.05f);
			REQUIRE(sameScale(previous.rowU[1], current.rowU[0]));
		}
		REQUIRE(std::abs(current.sunFade - previous.sunFade) < 0.05f);
		previous = current;
	}
}

TEST_CASE("The gap pattern tiles, repeats and leaves most of the canopy closed", "[light_beams]")
{
	constexpr uint32 size = 256;
	const std::vector<uint8> pattern = GenerateLightBeamPattern(size, 7);
	REQUIRE(pattern.size() == static_cast<size_t>(size) * size);
	CHECK(pattern == GenerateLightBeamPattern(size, 7));
	CHECK(pattern != GenerateLightBeamPattern(size, 8));

	double sum = 0.0;
	size_t dark = 0;
	int largestInside = 0;
	int largestSeam = 0;
	for (uint32 y = 0; y < size; ++y)
	{
		for (uint32 x = 0; x < size; ++x)
		{
			const int value = pattern[y * size + x];
			sum += value;
			dark += value < 8 ? 1 : 0;
			const int step = std::max(std::abs(value - pattern[y * size + (x + 1) % size]), std::abs(value - pattern[((y + 1) % size) * size + x]));
			(x + 1 == size || y + 1 == size ? largestSeam : largestInside) = std::max(x + 1 == size || y + 1 == size ? largestSeam : largestInside, step);
		}
	}

	const double mean = sum / (255.0 * size * size);
	CHECK(mean > 0.03);
	CHECK(mean < 0.12);
	CHECK(dark > size * size / 2);
	CHECK(*std::max_element(pattern.begin(), pattern.end()) > 220);
	CHECK(largestSeam <= largestInside);
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "interaction_sparkle_area.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		constexpr float MinRadius = 0.3f;
		constexpr float MaxRadius = 1.6f;
		constexpr float MinHeight = 0.35f;
		constexpr float MaxHeight = 2.2f;

		/// The light hugs the object: it starts a little outside its half width.
		constexpr float RadiusMargin = 1.1f;

		/// Share of a standing body's height that it covers to each side when it lies on the ground.
		constexpr float LyingReach = 0.45f;
		constexpr float LyingHeight = 0.4f;
	}

	InteractionSparkleArea GetObjectSparkleArea(const AABB& bounds)
	{
		const Vector3 center = bounds.GetCenter();
		const Vector3 size = bounds.GetSize();

		InteractionSparkleArea area;
		area.base = Vector3(center.x, bounds.min.y, center.z);
		area.radius = std::clamp(std::max(size.x, size.z) * 0.5f * RadiusMargin, MinRadius, MaxRadius);
		area.height = std::clamp(size.y, MinHeight, MaxHeight);
		return area;
	}

	InteractionSparkleArea GetCorpseSparkleArea(const AABB& bounds)
	{
		const Vector3 size = bounds.GetSize();
		const float reach = std::max(size.y * LyingReach, std::max(size.x, size.z) * 0.5f);

		InteractionSparkleArea area;
		area.radius = std::clamp(reach, MinRadius, MaxRadius);
		area.height = LyingHeight;
		return area;
	}

	float GetSparkleDensity(const InteractionSparkleArea& area)
	{
		const float surface = area.radius * (area.radius + area.height);
		const float reference = SparkleReferenceRadius * (SparkleReferenceRadius + SparkleReferenceHeight);
		return std::clamp(surface / reference, 0.7f, 3.0f);
	}
}

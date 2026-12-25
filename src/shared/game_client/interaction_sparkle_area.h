// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/aabb.h"
#include "math/vector3.h"

namespace mmo
{
	/// @brief The upright cylinder in which something that can be used or looted sparkles.
	struct InteractionSparkleArea
	{
		/// Middle of the bottom, relative to the node of the object.
		Vector3 base;

		/// Radius of the cylinder.
		float radius = 0.0f;

		/// Height of the cylinder.
		float height = 0.0f;
	};

	/// The size the effect file is authored for.
	constexpr float SparkleReferenceRadius = 0.5f;
	/// The size the effect file is authored for.
	constexpr float SparkleReferenceHeight = 0.6f;

	/// @brief The area of an object that can be used. It follows the size of the object, within limits:
	///	a herb must still catch the eye and a gate must not fill the screen.
	/// @param bounds Bounds of the object's mesh.
	[[nodiscard]] InteractionSparkleArea GetObjectSparkleArea(const AABB& bounds);

	/// @brief The area of a body that can be looted. The bounds describe the standing model, but the body
	///	lies on the ground, so its height becomes the width of the area.
	/// @param bounds Bounds of the unit's mesh.
	[[nodiscard]] InteractionSparkleArea GetCorpseSparkleArea(const AABB& bounds);

	/// @brief How many particles an area gets compared to the reference size, so that large objects do not
	///	look bare and small ones do not become a ball of light.
	[[nodiscard]] float GetSparkleDensity(const InteractionSparkleArea& area);
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "camera_collision.h"

#include "math/capsule.h"
#include "math/collision.h"
#include "scene_graph/movable_object.h"
#include "scene_graph/scene.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// @brief Free space between the near plane's corners and the sphere's surface.
		constexpr float probeMargin = 0.03f;

		/// @brief Upper limit of the probe radius: below the 0.25 collision radius of a character.
		constexpr float maxProbeRadius = 0.22f;

		/// @brief How much the sphere grows per unit of distance from the anchor.
		constexpr float probeGrowth = 0.25f;

		/// @brief A gap below this counts as contact.
		constexpr float contactTolerance = 0.002f;

		/// @brief Steps per triangle. Running out of them leaves the camera a little too close, never too far.
		constexpr int32 maxSweepSteps = 64;
	}

	float GetCameraProbeRadius(const float nearClip, const Radian& fovY, const float aspect)
	{
		const float halfHeight = nearClip * std::tan(fovY.GetValueRadians() * 0.5f);
		const float halfWidth = halfHeight * aspect;
		return std::min(std::sqrt(halfHeight * halfHeight + halfWidth * halfWidth) + probeMargin, maxProbeRadius);
	}

	float SweepCameraSphere(const Vector3& anchor, const Vector3& direction, const float maxDistance, const float radius,
		const std::vector<CollisionResult>& triangles)
	{
		float closest = maxDistance;

		for (const CollisionResult& triangle : triangles)
		{
			// The gap between sphere and triangle shrinks by at most 1 + probeGrowth per unit travelled,
			// so moving on by gap / (1 + probeGrowth) can never step through the triangle.
			float travelled = 0.0f;
			for (int32 step = 0; step < maxSweepSteps && travelled < closest; ++step)
			{
				Vector3 closestPoint;
				const float distance = std::sqrt(
					ClosestPointOnTriangle(anchor + direction * travelled, triangle.a, triangle.b, triangle.c, closestPoint));
				const float gap = distance - std::min(radius, travelled * probeGrowth);
				if (gap <= contactTolerance)
				{
					break;
				}

				travelled += gap / (1.0f + probeGrowth);
			}

			closest = std::min(closest, travelled);
		}

		return closest;
	}

	float FindCameraDistance(Scene& scene, const Vector3& anchor, const Vector3& direction, const float maxDistance, const float radius,
		const uint32 queryMask)
	{
		// The capsule around the whole way collects every triangle the sphere can touch
		const Capsule sweep(anchor, anchor + direction * maxDistance, radius);

		const auto query = scene.CreateAABBQuery(sweep.GetBounds());
		if (!query)
		{
			return maxDistance;
		}

		query->SetQueryMask(queryMask);
		query->Execute(*query);

		std::vector<CollisionResult> triangles;
		for (const auto& movable : query->GetLastResult())
		{
			const ICollidable* collidable = movable->GetCollidable();
			if (collidable && collidable->IsCollidable())
			{
				collidable->TestCapsuleCollision(sweep, triangles);
			}
		}

		return SweepCameraSphere(anchor, direction, maxDistance, radius, triangles);
	}
}

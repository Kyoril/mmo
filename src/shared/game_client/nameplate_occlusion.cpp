// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "nameplate_occlusion.h"

#include "math/ray.h"
#include "scene_graph/movable_object.h"
#include "scene_graph/scene.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// @brief A unit counts as seen when this many of its sight points are.
		constexpr size_t requiredVisiblePoints = 2;

		/// @brief Upper limit for the distance of the shoulders from the centre, because the bounds of a
		/// unit also contain its weapons, wings and tail.
		constexpr float maxShoulderOffset = 0.5f;

		/// @brief Hits this close to the end of the way are the ground or wall the unit touches.
		constexpr float endTolerance = 0.05f;

		/// @brief Whether an object is hit on the way of a ray.
		bool BlocksRay(const MovableObject& movable, const Ray& ray, const float length)
		{
			// Terrain tiles test every triangle, so the box comes first
			const AABB& bounds = movable.GetWorldBoundingBox(true);
			if (!bounds.IsNull())
			{
				const auto [entersBounds, boundsDistance] = ray.IntersectsAABB(bounds);
				if (!entersBounds || boundsDistance > length)
				{
					return false;
				}
			}

			CollisionResult hit{};
			if (!movable.GetCollidable()->TestRayCollision(ray, hit))
			{
				return false;
			}

			// Some collidables treat the ray as endless
			return (hit.contactPoint - ray.origin).GetSquaredLength() < length * length;
		}
	}

	void NameplateOcclusion::SetOccluded(const bool occluded)
	{
		m_occluded = occluded;
	}

	void NameplateOcclusion::Update(const float elapsed, const bool alwaysShow)
	{
		if (!m_occluded || alwaysShow)
		{
			m_graceTime = NameplateOcclusionGraceTime;
			m_opacity = alwaysShow ? 1.0f : std::min(1.0f, m_opacity + elapsed / NameplateOcclusionFadeInTime);
			return;
		}

		// Only the time beyond the grace time fades, so the result does not depend on the frame rate
		const float fadeTime = std::max(0.0f, elapsed - m_graceTime);
		m_graceTime = std::max(0.0f, m_graceTime - elapsed);
		m_opacity = std::max(0.0f, m_opacity - fadeTime / NameplateOcclusionFadeOutTime);
	}

	std::array<Vector3, 5> GetSightPoints(const Vector3& viewPoint, const AABB& bounds)
	{
		const Vector3 center = (bounds.min + bounds.max) * 0.5f;
		const Vector3 size = bounds.max - bounds.min;

		Vector3 side(viewPoint.z - center.z, 0.0f, center.x - viewPoint.x);
		if (side.Normalize() <= 0.0f)
		{
			side = Vector3::UnitX;
		}

		const float shoulder = std::min(std::min(size.x, size.z) * 0.35f, maxShoulderOffset);

		const auto atHeight = [&](const float factor)
		{
			return Vector3(center.x, bounds.min.y + size.y * factor, center.z);
		};

		return {
			atHeight(0.9f),
			atHeight(0.75f) + side * shoulder,
			atHeight(0.75f) - side * shoulder,
			atHeight(0.5f),
			atHeight(0.25f)
		};
	}

	bool IsOccludedByScene(Scene& scene, const Vector3& viewPoint, const AABB& bounds, const uint32 queryMask)
	{
		const std::array<Vector3, 5> points = GetSightPoints(viewPoint, bounds);

		AABB queryBounds(viewPoint, viewPoint);
		for (const Vector3& point : points)
		{
			queryBounds.Combine(point);
		}

		const auto query = scene.CreateAABBQuery(queryBounds);
		if (!query)
		{
			return false;
		}

		query->SetQueryMask(queryMask);
		query->Execute(*query);

		std::vector<const MovableObject*> blockers;
		for (const MovableObject* movable : query->GetLastResult())
		{
			const ICollidable* collidable = movable->GetCollidable();
			if (collidable && collidable->IsCollidable())
			{
				blockers.push_back(movable);
			}
		}

		size_t visiblePoints = 0;
		for (const Vector3& point : points)
		{
			const float length = (point - viewPoint).GetLength() - endTolerance;
			if (length <= 0.0f)
			{
				return false;
			}

			const Ray ray(viewPoint, point);
			const auto blocker = std::find_if(blockers.begin(), blockers.end(), [&](const MovableObject* movable)
			{
				return BlocksRay(*movable, ray, length);
			});

			if (blocker == blockers.end())
			{
				if (++visiblePoints >= requiredVisiblePoints)
				{
					return false;
				}
			}
			else
			{
				// What hid one point most likely hides the next one too
				std::iter_swap(blockers.begin(), blocker);
			}
		}

		return true;
	}
}

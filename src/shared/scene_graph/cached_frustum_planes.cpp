// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cached_frustum_planes.h"

namespace mmo
{
	CachedFrustumPlanes::CachedFrustumPlanes(const Camera& camera)
		: farDistance(camera.GetFarClipDistance())
	{
		// Extract all frustum planes at once for caching
		camera.ExtractFrustumPlanes(&planes[0]);
	}

	AABBVisibility CachedFrustumPlanes::GetVisibility(const AABB& bound) const
	{
		if (bound.IsNull())
		{
			return aabb_visibility::None;
		}

		// Get center of the box
		const Vector3 center = bound.GetCenter();

		// Get the half-size of the box
		const Vector3 halfSize = bound.GetExtents();

		bool allInside = true;

		for (int plane = 0; plane < 6; ++plane)
		{
			// Skip far plane if infinite view frustum
			if (plane == FrustumPlaneFar && farDistance == 0)
				continue;
				
			// Check against each frustum plane
			const Plane::Side side = planes[plane].GetSide(center, halfSize);
			if (side == Plane::NegativeSide) return aabb_visibility::None;

			// We can't return now as the box could be later on the negative side of a plane.
			if (side == Plane::BothSides)
			{
				allInside = false;
			}
		}

		if (allInside)
		{
			return aabb_visibility::Full;
		}

		return aabb_visibility::Partial;
	}
	
	bool CachedFrustumPlanes::IsVisible(const AABB& bound) const
	{
		// Null boxes always invisible
		if (bound.IsNull()) return false;

		const Vector3 center = bound.GetCenter();
		const Vector3 halfSize = bound.GetExtents();

		// For each plane, see if all points are on the negative side
		// If so, object is not visible
		for (int plane = 0; plane < 6; ++plane)
		{
			// Skip far plane if infinite view frustum
			if (plane == FrustumPlaneFar && farDistance == 0)
				continue;

			Plane::Side side = planes[plane].GetSide(center, halfSize);
			if (side == Plane::NegativeSide)
			{
				return false;
			}
		}

		return true;
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "camera.h"

#include "math/aabb.h"
#include "math/plane.h"

#include <array>

namespace mmo
{
	/// @brief A copy of the frustum planes of a camera, to test many boxes against, also on worker threads.
	struct CachedFrustumPlanes
	{
		std::array<Plane, 6> planes;
		float farDistance;

		/// @brief Copies the planes of a camera, which may have to be updated for it. Main thread only.
		explicit CachedFrustumPlanes(const Camera& camera);

		/// @brief Tells whether a box is completely, partly or not at all between the planes.
		[[nodiscard]] AABBVisibility GetVisibility(const AABB& bound) const;

		/// @brief Tells whether a box is at least partly between the planes, just like Camera::IsVisible.
		[[nodiscard]] bool IsVisible(const AABB& bound) const;
	};
}

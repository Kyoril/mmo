// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/vector3.h"

#include <cmath>

namespace mmo
{
	/// @brief What the map of an orthographic shadow camera covers, in light space (z runs along the light).
	/// @details Lets a map that was rendered with a margin be used until the view leaves the margin.
	struct ShadowWindow
	{
		/// @brief Centre of the covered sphere.
		Vector3 center;
		/// @brief Radius of the covered sphere, which is half the width of the map.
		float radius { 0.0f };
		/// @brief Distance from the centre toward the light up to which casters are in the map.
		float lightwardReach { 0.0f };

		/// @brief Whether a map of this window can be used where the other one is needed.
		/// @param needed The window the current view needs.
		[[nodiscard]] bool Contains(const ShadowWindow& needed) const
		{
			const Vector3 offset = needed.center - center;
			const float slack = radius - needed.radius;
			return std::abs(offset.x) <= slack
				&& std::abs(offset.y) <= slack
				&& offset.z <= slack
				&& needed.lightwardReach - offset.z <= lightwardReach;
		}
	};
}

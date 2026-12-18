// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/vector3.h"

#include <algorithm>

namespace mmo
{
	/// @brief Hemispheric ambient term of the deferred lighting pass.
	/// @remark Mirrored in shaders/PS_DeferredLighting.hlsl and, for previews, in the forward variant
	///         of MaterialCompilerHlsl; change them together. Dependency-free
	///         (math only) so the headless deferred_shading_tests target can compile it.
	namespace ambient_hemisphere
	{
		/// @brief Per-channel share added to the ambient colour for a surface facing straight up and
		///        removed for one facing straight down. Up gets more and cooler light (sky), down less
		///        and warmer light (ground bounce). A vertical surface gets exactly the ambient colour,
		///        so the average over all directions is unchanged.
		constexpr float SkyDelta[3] = { 0.10f, 0.18f, 0.35f };

		/// @brief Ambient light arriving at a surface.
		/// @param ambient The scene's ambient colour.
		/// @param normalY Y component of the surface's world space normal; clamped to [-1, 1].
		/// @return The ambient colour weighted by how far the surface faces the sky.
		inline Vector3 Evaluate(const Vector3& ambient, const float normalY)
		{
			const float t = std::clamp(normalY, -1.0f, 1.0f);
			return Vector3(
				ambient.x * (1.0f + SkyDelta[0] * t),
				ambient.y * (1.0f + SkyDelta[1] * t),
				ambient.z * (1.0f + SkyDelta[2] * t));
		}
	}
}

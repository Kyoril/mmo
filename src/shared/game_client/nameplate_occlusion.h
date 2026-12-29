// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/aabb.h"
#include "math/vector3.h"

#include <array>

namespace mmo
{
	class Scene;

	/// @brief Seconds a nameplate stays fully visible after its unit went out of sight.
	constexpr float NameplateOcclusionGraceTime = 1.0f;

	/// @brief Seconds the plate then takes to fade out.
	constexpr float NameplateOcclusionFadeOutTime = 0.6f;

	/// @brief Seconds the plate takes to fade in once its unit is in sight.
	constexpr float NameplateOcclusionFadeInTime = 0.2f;

	/// @brief Turns "the unit is hidden behind geometry" into the opacity of its nameplate.
	///
	/// A plate outlives the sight of its unit for a moment and then fades out, so units passing behind
	/// a pillar or a corner do not make their plates flicker. A unit that was never in sight shows no
	/// plate at all, so plates do not flash up behind walls when units come into range.
	class NameplateOcclusion final
	{
	public:
		/// @brief Sets the result of the latest sight test.
		void SetOccluded(bool occluded);

		/// @brief Advances the fade.
		/// @param elapsed Seconds since the last call.
		/// @param alwaysShow True for units whose plate is shown through walls, like the selected one.
		void Update(float elapsed, bool alwaysShow);

		/// @brief Gets the opacity factor of the plate between 0 (gone) and 1.
		[[nodiscard]] float GetOpacity() const { return m_opacity; }

	private:
		/// Whether the unit was hidden in the latest sight test. Also true before the first test.
		bool m_occluded = true;

		/// Seconds left before the plate starts to fade out.
		float m_graceTime = 0.0f;

		/// Current opacity factor.
		float m_opacity = 0.0f;
	};

	/// @brief Gets the points on a unit that a sight test looks at: head, both shoulders, centre and legs.
	/// @param viewPoint Position of the camera, which decides where left and right are.
	/// @param bounds World space bounds of the unit.
	/// @return The points in world space, inside the bounds.
	std::array<Vector3, 5> GetSightPoints(const Vector3& viewPoint, const AABB& bounds);

	/// @brief Checks whether geometry hides a unit from the camera, apart from a single visible spot.
	/// @param scene The scene to query.
	/// @param viewPoint Position of the camera.
	/// @param bounds World space bounds of the unit.
	/// @param queryMask Query flags of the objects that block the sight.
	/// @return True if at most one of the unit's sight points can be seen.
	bool IsOccludedByScene(Scene& scene, const Vector3& viewPoint, const AABB& bounds, uint32 queryMask);
}

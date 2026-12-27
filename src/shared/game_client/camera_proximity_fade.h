// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/aabb.h"
#include "math/vector3.h"

namespace mmo
{
	/// @brief Fades a figure out while the camera is so close that it would look into or through its mesh.
	///
	/// A figure is either there or gone, and only fades for the moment in between: one that stays half
	/// transparent shows its inside.
	class CameraProximityFade final
	{
	public:
		/// @brief Free space between camera and body below which the figure disappears. Covers the near
		///        plane's corners and what sticks out of the body, like arms and weapons.
		static constexpr float HideGap = 0.45f;

		/// @brief Free space between camera and body above which it comes back. Larger than HideGap, so a
		///        camera that shakes or a figure that sways does not make it flicker.
		static constexpr float ShowGap = 0.6f;

		/// @brief How long a fade takes.
		static constexpr float FadeSeconds = 0.15f;

	public:
		/// @brief Free space between a point and the body of a figure.
		///
		/// The body is the box around the mesh, but not wider than it is long: models are made with their arms
		/// or wings stretched out to the sides, and an empty space beside a figure must not count as body.
		/// @param meshBounds Bounds of the mesh, which looks along the z axis and has y as its up axis.
		/// @param scale Scale of the figure in the world.
		/// @param offset The point relative to the figure's origin, in world units along the axes of the mesh.
		/// @return Distance in world units, 0 inside the body.
		[[nodiscard]] static float GetGap(const AABB& meshBounds, const Vector3& scale, const Vector3& offset);

		/// @brief Decides whether the figure is to be seen and moves its opacity on.
		/// @param gap Free space between camera and body, see GetGap.
		/// @param deltaTime Seconds since the last call.
		void Update(float gap, float deltaTime);

		/// @brief How much of the figure is to be seen, from 0 to 1.
		[[nodiscard]] float GetOpacity() const { return m_opacity; }

	private:
		float m_opacity { 1.0f };
		bool m_isTooClose { false };
	};
}

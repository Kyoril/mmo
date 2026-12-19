// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// @brief Camera of a model which stands at the origin of a stage, looking horizontally at it.
	struct StageCamera
	{
		/// Distance between the camera and the model in world units.
		float distance = 5.0f;

		/// Height of the camera above the ground the model stands on.
		float height = 1.0f;

		/// How far the camera stepped to its right while it keeps the model's feet in the same place on
		/// screen: what lies behind the model shifts one way, what lies in front of it the other.
		float swayX = 0.0f;

		/// The same for a step upwards.
		float swayY = 0.0f;
	};

	/// @brief A point on the screen, in pixels.
	struct StagePoint
	{
		float x = 0.0f;
		float y = 0.0f;
	};

	/// @brief Turns a painted backdrop into a simple room: the part of the painting below a given line
	///        lies on the ground the model stands on, the part above it is a wall behind the model.
	///
	/// The painting is laid into that room as it looks from a reference camera, so from there it shows
	/// undistorted. From any other camera its ground moves with the model's feet, while the wall, being
	/// farther away, moves less - which is what makes a flat painting read as a place with depth.
	class StageProjection final
	{
	public:
		/// @param center Screen position the camera looks at (the centre of the model's frame).
		/// @param focalLength Focal length of the model's camera in pixels.
		/// @param reference The camera from which the painting shows undistorted.
		/// @param wallY Screen row where ground and wall meet, as seen by the reference camera. Has to
		///        lie below the centre, since the horizon is at its height.
		StageProjection(const StagePoint& center, float focalLength, const StageCamera& reference, float wallY);

	public:
		/// @brief Focal length in pixels of a perspective camera.
		/// @param viewHeight Height of the rendered image in pixels.
		/// @param fovY Vertical field of view in radians.
		[[nodiscard]] static float GetFocalLength(float viewHeight, float fovY);

		/// @brief Projects a point on the ground.
		/// @param x World units to the right of the model.
		/// @param depth World units behind the model, negative in front of it.
		/// @param camera The camera to project for.
		[[nodiscard]] StagePoint ProjectGround(float x, float depth, const StageCamera& camera) const;

		/// @brief Moves a point of the painting from where the reference camera sees it to where the
		///        given camera sees it.
		[[nodiscard]] StagePoint Reproject(const StagePoint& point, const StageCamera& camera) const;

	private:
		[[nodiscard]] StagePoint Project(float x, float y, float depth, const StageCamera& camera) const;

	private:
		StagePoint m_center;
		float m_focalLength;
		StageCamera m_reference;
		float m_wallY;
		float m_wallDistance;
	};
}

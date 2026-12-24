// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/radian.h"
#include "math/vector3.h"

#include <vector>

namespace mmo
{
	class Scene;
	struct CollisionResult;

	/// @brief Radius of the sphere that keeps a camera's near plane out of the walls beside it.
	///
	/// A single ray stops the camera's centre in front of a wall, but the near plane has a width: next to
	/// a wall it reaches through and shows what is behind. The radius covers the near plane's corners and
	/// stays below a character's collision radius, so walking along a wall does not pull the camera in.
	/// @param nearClip Distance of the near plane.
	/// @param fovY Vertical field of view.
	/// @param aspect Width of the view divided by its height.
	/// @return The radius in world units.
	float GetCameraProbeRadius(float nearClip, const Radian& fovY, float aspect);

	/// @brief How far a camera can move back from its anchor before a sphere around it touches a triangle.
	///
	/// The sphere grows from a point at the anchor to its full radius within the first metre, so an anchor
	/// close to a wall or a ceiling does not count as blocked.
	/// @param anchor The point the camera looks at.
	/// @param direction Normalized direction from the anchor to the camera.
	/// @param maxDistance Wanted distance of the camera.
	/// @param radius Full radius of the sphere, see GetCameraProbeRadius.
	/// @param triangles Triangles near the way, taken from the vertices of the collision results.
	/// @return Distance between 0 and maxDistance.
	float SweepCameraSphere(const Vector3& anchor, const Vector3& direction, float maxDistance, float radius,
		const std::vector<CollisionResult>& triangles);

	/// @brief Same as SweepCameraSphere, against the collidable objects of a scene.
	/// @param scene The scene to query.
	/// @param anchor The point the camera looks at.
	/// @param direction Normalized direction from the anchor to the camera.
	/// @param maxDistance Wanted distance of the camera.
	/// @param radius Full radius of the sphere, see GetCameraProbeRadius.
	/// @param queryMask Query flags of the objects that block the camera.
	/// @return Distance between 0 and maxDistance.
	float FindCameraDistance(Scene& scene, const Vector3& anchor, const Vector3& direction, float maxDistance, float radius,
		uint32 queryMask);
}

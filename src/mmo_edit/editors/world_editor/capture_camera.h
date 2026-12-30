// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "editor_viewpoint.h"

#include "base/typedefs.h"
#include "math/quaternion.h"
#include "math/radian.h"
#include "math/degree.h"
#include "math/vector3.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <vector>

namespace mmo
{
	/// @brief A shot described by what it shows instead of by where the camera stands.
	struct CaptureAim final
	{
		/// @brief World position in the middle of the picture.
		Vector3 target;

		/// @brief Wanted distance of the camera in metres.
		float distance = 8.0f;

		/// @brief Direction the camera looks in, as in EditorViewpoint.
		float yawDegrees = 0.0f;

		/// @brief Elevation the camera looks in; negative looks down on the target.
		float pitchDegrees = -15.0f;

		/// @brief Vertical field of view in degrees.
		float fovDegrees = 45.0f;
	};

	/// @brief Height of the terrain at x, z, or nothing where there is none.
	using CaptureGroundHeight = std::function<std::optional<float>(float, float)>;

	/// @brief Distance from the first point to the first solid surface on the way to the second, or nothing.
	using CaptureFirstHit = std::function<std::optional<float>(const Vector3&, const Vector3&)>;

	/// @brief Distance from `from` to the first triangle on the way to `to`, seen from both sides, or nothing.
	[[nodiscard]] inline std::optional<float> FirstTriangleHit(const std::vector<Vector3>& vertices, const std::vector<uint32>& indices, const Vector3& from, const Vector3& to)
	{
		Vector3 direction = to - from;
		const float length = direction.GetLength();
		if (length <= 0.0001f)
		{
			return std::nullopt;
		}
		direction /= length;

		std::optional<float> nearest;
		for (size_t i = 0; i + 2 < indices.size(); i += 3)
		{
			const Vector3& a = vertices[indices[i]];
			const Vector3 edge1 = vertices[indices[i + 1]] - a;
			const Vector3 edge2 = vertices[indices[i + 2]] - a;
			const Vector3 p = direction.Cross(edge2);
			const float determinant = edge1.Dot(p);
			if (std::abs(determinant) < 1.0e-8f)
			{
				continue;
			}

			const Vector3 offset = from - a;
			const float u = offset.Dot(p) / determinant;
			const Vector3 q = offset.Cross(edge1);
			const float v = direction.Dot(q) / determinant;
			const float distance = edge2.Dot(q) / determinant;
			if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && distance >= 0.0f && distance <= nearest.value_or(length))
			{
				nearest = distance;
			}
		}
		return nearest;
	}

	/// @brief Places the camera for a shot: above the ground, in front of whatever solid thing or hill stands
	///        between it and the target, and turned so that the target stays in the middle.
	[[nodiscard]] inline EditorViewpoint AimCamera(const CaptureAim& aim, const CaptureGroundHeight& ground, const CaptureFirstHit& hit)
	{
		constexpr float aboveGround = 0.5f;
		constexpr float beforeWall = 0.3f;
		constexpr float step = 0.25f;

		const Quaternion orientation = Quaternion(Degree(aim.yawDegrees), Vector3::UnitY) * Quaternion(Degree(aim.pitchDegrees), Vector3::UnitX);
		Vector3 eye = aim.target - orientation * Vector3::NegativeUnitZ * aim.distance;

		const auto raise = [&]()
		{
			if (const auto height = ground(eye.x, eye.z); height && eye.y < *height + aboveGround)
			{
				eye.y = *height + aboveGround;
			}
		};
		raise();

		Vector3 away = eye - aim.target;
		const float length = away.GetLength();
		away /= length;

		float free = length;
		bool blocked = false;
		if (const auto wall = hit(aim.target, eye))
		{
			free = *wall;
			blocked = true;
		}
		for (float distance = step; distance < free; distance += step)
		{
			const Vector3 point = aim.target + away * distance;
			if (const auto height = ground(point.x, point.z); height && point.y < *height)
			{
				free = distance;
				blocked = true;
				break;
			}
		}
		if (blocked)
		{
			eye = aim.target + away * std::max(free - beforeWall, std::min(free, beforeWall));
		}

		const Vector3 look = aim.target - eye;
		EditorViewpoint viewpoint;
		viewpoint.position = eye;
		viewpoint.pitchDegrees = Radian(std::atan2(look.y, std::sqrt(look.x * look.x + look.z * look.z))).GetValueDegrees();
		// Straight above or below the target there is no direction to read, so the wanted one stays.
		viewpoint.yawDegrees = std::abs(viewpoint.pitchDegrees) > 88.0f ? aim.yawDegrees : Radian(std::atan2(-look.x, -look.z)).GetValueDegrees();
		if (viewpoint.yawDegrees < 0.0f)
		{
			viewpoint.yawDegrees += 360.0f;
		}
		viewpoint.fovDegrees = aim.fovDegrees;
		return viewpoint;
	}
}

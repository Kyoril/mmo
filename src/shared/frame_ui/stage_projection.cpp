// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "stage_projection.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// Points closer to the camera than this (or behind it) are pushed out to it. At this distance
		/// the ground is far below the lower screen edge already.
		constexpr float MinCameraDistance = 0.2f;
	}

	StageProjection::StageProjection(const StagePoint& center, const float focalLength, const StageCamera& reference, const float wallY)
		: m_center(center)
		, m_focalLength(std::max(1.0f, focalLength))
		, m_reference(reference)
		, m_wallY(std::max(wallY, center.y + 1.0f))
		, m_wallDistance(m_focalLength * reference.height / (m_wallY - center.y))
	{
	}

	float StageProjection::GetFocalLength(const float viewHeight, const float fovY)
	{
		return viewHeight * 0.5f / std::tan(fovY * 0.5f);
	}

	StagePoint StageProjection::ProjectGround(const float x, const float depth, const StageCamera& camera) const
	{
		return Project(x, 0.0f, depth, camera);
	}

	StagePoint StageProjection::Reproject(const StagePoint& point, const StageCamera& camera) const
	{
		const bool isGround = point.y > m_wallY;
		const float distance = isGround
			? m_focalLength * m_reference.height / (point.y - m_center.y)
			: m_wallDistance;

		const float x = (point.x - m_center.x) * distance / m_focalLength;
		const float y = isGround ? 0.0f : m_reference.height - (point.y - m_center.y) * distance / m_focalLength;
		return Project(x, y, distance - m_reference.distance, camera);
	}

	StagePoint StageProjection::Project(const float x, const float y, const float depth, const StageCamera& camera) const
	{
		const float scale = m_focalLength / std::max(MinCameraDistance, camera.distance + depth);

		// Swaying turns around the model's feet, where this scale equals the one above.
		const float feetScale = m_focalLength / std::max(MinCameraDistance, camera.distance);
		const float sway = feetScale - scale;
		return { m_center.x + x * scale + camera.swayX * sway, m_center.y + (camera.height - y) * scale - camera.swayY * sway };
	}
}

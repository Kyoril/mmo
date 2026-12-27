// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "camera_proximity_fade.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	float CameraProximityFade::GetGap(const AABB& meshBounds, const Vector3& scale, const Vector3& offset)
	{
		const Vector3 center = meshBounds.GetCenter() * scale;
		const Vector3 halfSize = (meshBounds.max - meshBounds.min) * 0.5f * scale;
		const float halfWidth = std::min(halfSize.x, halfSize.z);

		const Vector3 outside(
			std::max(std::abs(offset.x - center.x) - halfWidth, 0.0f),
			std::max(std::abs(offset.y - center.y) - halfSize.y, 0.0f),
			std::max(std::abs(offset.z - center.z) - halfSize.z, 0.0f));
		return outside.GetLength();
	}

	void CameraProximityFade::Update(const float gap, const float deltaTime)
	{
		// Inside the body even a single frame of fading would show the mesh from within
		if (gap <= 0.0f)
		{
			m_isTooClose = true;
			m_opacity = 0.0f;
			return;
		}

		m_isTooClose = gap < (m_isTooClose ? ShowGap : HideGap);

		const float step = deltaTime / FadeSeconds;
		m_opacity = std::clamp(m_opacity + (m_isTooClose ? -step : step), 0.0f, 1.0f);
	}
}

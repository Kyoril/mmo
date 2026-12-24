// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage_lod_group.h"

#include "base/macros.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace mmo
{
	namespace
	{
		/// The levels stay as they are until the viewer has moved this far.
		constexpr float UpdateDistance = 1.5f;

		/// A plant gets its detail back only this much closer than it lost it. Otherwise plants at the
		/// border would keep changing while the camera circles around the player.
		constexpr float ReturnFactor = 0.85f;

		/// Distance of a level: a fixed part plus a part that grows with the plant, which keeps bushes
		/// close to the player in full detail although they are small on the screen early on.
		struct LevelRule
		{
			float base;
			float perRadius;
		};

		constexpr std::array<LevelRule, FoliageLodGroup::MaxLevels - 1> LevelRules = { { { 22.0f, 4.0f }, { 55.0f, 9.0f } } };
	}

	FoliageLodGroup::FoliageLodGroup(std::vector<Vector4> spheres, const uint8 levelCount)
		: m_spheres(std::move(spheres))
		, m_levels(m_spheres.size(), 0)
		, m_instances(levelCount)
	{
		ASSERT(levelCount > 1 && levelCount <= MaxLevels);
		for (uint32 i = 0; i < m_spheres.size(); ++i)
		{
			m_instances[0].push_back(i);
		}
	}

	float FoliageLodGroup::GetLevelDistance(const uint8 level, const float radius)
	{
		ASSERT(level > 0 && level < MaxLevels);
		return LevelRules[level - 1].base + LevelRules[level - 1].perRadius * radius;
	}

	void FoliageLodGroup::Update(const std::vector<Vector3>& viewpoints, const float distanceScale)
	{
		const bool unchanged = distanceScale == m_distanceScale && viewpoints.size() == m_viewpoints.size()
			&& std::equal(viewpoints.begin(), viewpoints.end(), m_viewpoints.begin(), [](const Vector3& a, const Vector3& b)
			{
				return (a - b).GetSquaredLength() < UpdateDistance * UpdateDistance;
			});
		if (unchanged || viewpoints.empty())
		{
			return;
		}

		m_viewpoints = viewpoints;
		m_distanceScale = distanceScale;

		for (std::vector<uint32>& instances : m_instances)
		{
			instances.clear();
		}

		for (uint32 i = 0; i < m_spheres.size(); ++i)
		{
			const Vector4& sphere = m_spheres[i];
			uint8 level = 0;
			if (distanceScale > 0.0f)
			{
				float nearest = std::numeric_limits<float>::max();
				for (const Vector3& viewpoint : viewpoints)
				{
					nearest = std::min(nearest, (Vector3(sphere.x, sphere.y, sphere.z) - viewpoint).GetSquaredLength());
				}
				const float distance = std::sqrt(nearest);

				for (uint8 candidate = 1; candidate < m_instances.size(); ++candidate)
				{
					const float limit = GetLevelDistance(candidate, sphere.w) * distanceScale;
					if (distance >= (m_levels[i] >= candidate ? limit * ReturnFactor : limit))
					{
						level = candidate;
					}
				}
			}

			m_levels[i] = level;
			m_instances[level].push_back(i);
		}
	}
}

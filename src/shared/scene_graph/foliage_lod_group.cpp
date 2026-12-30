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
		/// The levels stay as they are until the viewer has moved this far, or this share of the way to the
		/// nearest plant, which is hardly more of a difference. Without the share every step would count for
		/// the plants of the whole land.
		constexpr float MinUpdateDistance = 1.5f;
		constexpr float MaxUpdateDistance = 10.0f;
		constexpr float UpdateDistanceShare = 0.02f;

		/// A viewer that moved this far between two calls did not walk, but came out somewhere else.
		constexpr float LeapDistance = 25.0f;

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

		constexpr std::array<LevelRule, FoliageLodGroup::MaxLevels - 1> LevelRules = { { { 22.0f, 4.0f }, { 55.0f, 9.0f }, { 120.0f, 22.0f } } };

		/// From here on a plant is about four pixels large, a small one less: a fern in a wood that is a kilometre
		/// away. On the slowest views half of all plants were that small.
		constexpr LevelRule VanishRule = { 150.0f, 500.0f };

		/// Whether every viewpoint is within a distance of the one it replaces.
		bool AllWithin(const std::vector<Vector3>& a, const std::vector<Vector3>& b, const float distance)
		{
			return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [distance](const Vector3& p, const Vector3& q)
			{
				return (p - q).GetSquaredLength() < distance * distance;
			});
		}
	}

	FoliageLodGroup::FoliageLodGroup(std::vector<Vector4> spheres, const uint8 levelCount)
		: m_spheres(std::move(spheres))
		, m_plants(m_spheres.size())
		, m_instances(levelCount)
	{
		ASSERT(levelCount > 0 && levelCount <= MaxLevels);

		if (!m_spheres.empty())
		{
			Vector3 minimum(m_spheres[0].x, m_spheres[0].y, m_spheres[0].z);
			Vector3 maximum = minimum;
			for (const Vector4& sphere : m_spheres)
			{
				minimum = Vector3(std::min(minimum.x, sphere.x), std::min(minimum.y, sphere.y), std::min(minimum.z, sphere.z));
				maximum = Vector3(std::max(maximum.x, sphere.x), std::max(maximum.y, sphere.y), std::max(maximum.z, sphere.z));
			}
			m_center = (minimum + maximum) * 0.5f;
			m_radius = (maximum - minimum).GetLength() * 0.5f;
		}
		RebuildLists();
	}

	float FoliageLodGroup::GetLevelDistance(const uint8 level, const float radius)
	{
		ASSERT(level > 0 && level < MaxLevels);
		return LevelRules[level - 1].base + LevelRules[level - 1].perRadius * radius;
	}

	float FoliageLodGroup::GetVanishDistance(const float radius)
	{
		return VanishRule.base + VanishRule.perRadius * radius;
	}

	float FoliageLodGroup::GetCoverage(const uint8 level, const uint32 instance) const
	{
		const Plant& plant = m_plants[instance];
		if (plant.previousLevel == NoLevel)
		{
			return 1.0f;
		}
		return level == plant.level ? plant.progress : plant.progress - 1.0f;
	}

	bool FoliageLodGroup::Update(const std::vector<Vector3>& viewpoints, const float distanceScale, const float deltaSeconds)
	{
		if (viewpoints.empty())
		{
			return false;
		}

		// A plant in transition keeps its goal, so once it is there it may be due for another one
		const bool fadeEnded = AdvanceFades(deltaSeconds);
		if (!fadeEnded && distanceScale == m_distanceScale && AllWithin(viewpoints, m_viewpoints, m_updateDistance))
		{
			return false;
		}

		const bool leap = !AllWithin(viewpoints, m_viewpoints, LeapDistance);
		m_viewpoints = viewpoints;
		m_distanceScale = distanceScale;
		m_updateDistance = ChooseUpdateDistance(viewpoints);

		if (leap)
		{
			m_fading.clear();
		}
		for (uint32 i = 0; i < m_plants.size(); ++i)
		{
			Plant& plant = m_plants[i];
			if (leap)
			{
				plant.level = ChooseLevel(i);
				plant.previousLevel = NoLevel;
				plant.progress = 1.0f;
			}
			else if (plant.previousLevel == NoLevel)
			{
				if (const uint8 level = ChooseLevel(i); level != plant.level)
				{
					plant.previousLevel = plant.level;
					plant.level = level;
					plant.progress = 0.0f;
					m_fading.push_back(i);
				}
			}
		}
		RebuildLists();
		return true;
	}

	bool FoliageLodGroup::AdvanceFades(const float deltaSeconds)
	{
		const size_t before = m_fading.size();
		std::erase_if(m_fading, [this, deltaSeconds](const uint32 i)
		{
			Plant& plant = m_plants[i];
			plant.progress += deltaSeconds / FadeSeconds;
			if (plant.progress < 1.0f)
			{
				return false;
			}
			plant.progress = 1.0f;
			plant.previousLevel = NoLevel;
			return true;
		});
		return m_fading.size() != before;
	}

	uint8 FoliageLodGroup::ChooseLevel(const uint32 instance) const
	{
		if (m_distanceScale <= 0.0f)
		{
			return 0;
		}

		const Vector4& sphere = m_spheres[instance];
		float nearest = std::numeric_limits<float>::max();
		for (const Vector3& viewpoint : m_viewpoints)
		{
			nearest = std::min(nearest, (Vector3(sphere.x, sphere.y, sphere.z) - viewpoint).GetSquaredLength());
		}
		const float distance = std::sqrt(nearest);

		uint8 level = 0;
		for (uint8 candidate = 1; candidate < m_instances.size(); ++candidate)
		{
			const float limit = GetLevelDistance(candidate, sphere.w) * m_distanceScale;
			if (distance >= (m_plants[instance].level >= candidate ? limit * ReturnFactor : limit))
			{
				level = candidate;
			}
		}

		const uint8 vanished = static_cast<uint8>(m_instances.size());
		const float vanishDistance = GetVanishDistance(sphere.w) * m_distanceScale;
		return distance >= (m_plants[instance].level == vanished ? vanishDistance * ReturnFactor : vanishDistance) ? vanished : level;
	}

	float FoliageLodGroup::ChooseUpdateDistance(const std::vector<Vector3>& viewpoints) const
	{
		float nearest = std::numeric_limits<float>::max();
		for (const Vector3& viewpoint : viewpoints)
		{
			nearest = std::min(nearest, (m_center - viewpoint).GetLength() - m_radius);
		}
		return std::clamp(nearest * UpdateDistanceShare, MinUpdateDistance, MaxUpdateDistance);
	}

	void FoliageLodGroup::RebuildLists()
	{
		for (std::vector<uint32>& instances : m_instances)
		{
			instances.clear();
		}
		for (uint32 i = 0; i < m_plants.size(); ++i)
		{
			if (m_plants[i].level < m_instances.size())
			{
				m_instances[m_plants[i].level].push_back(i);
			}
			if (m_plants[i].previousLevel < m_instances.size())
			{
				m_instances[m_plants[i].previousLevel].push_back(i);
			}
		}
	}
}

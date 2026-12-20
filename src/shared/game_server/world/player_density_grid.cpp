// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_density_grid.h"

#include "base/macros.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	PlayerDensityGrid::PlayerDensityGrid(const float radius)
		: m_radius(radius)
	{
		ASSERT(radius > 0.0f);
	}

	void PlayerDensityGrid::Clear()
	{
		for (auto it = m_cells.begin(); it != m_cells.end();)
		{
			// Nobody was here in the last snapshot either: forget cells players have left for good
			if (it->second.empty())
			{
				it = m_cells.erase(it);
				continue;
			}

			it->second.clear();
			++it;
		}
	}

	void PlayerDensityGrid::Add(const Vector3& position)
	{
		if (!std::isfinite(position.x) || !std::isfinite(position.z))
		{
			return;
		}

		m_cells[ToKey(ToCell(position.x), ToCell(position.z))].push_back({ position.x, position.z });
	}

	uint32 PlayerDensityGrid::CountNear(const Vector3& position, const uint32 limit) const
	{
		if (limit == 0 || !std::isfinite(position.x) || !std::isfinite(position.z))
		{
			return 0;
		}

		const int32 centerX = ToCell(position.x);
		const int32 centerZ = ToCell(position.z);
		const float radiusSquared = m_radius * m_radius;

		uint32 count = 0;
		for (int32 cellX = centerX - 1; cellX <= centerX + 1; ++cellX)
		{
			for (int32 cellZ = centerZ - 1; cellZ <= centerZ + 1; ++cellZ)
			{
				const auto cell = m_cells.find(ToKey(cellX, cellZ));
				if (cell == m_cells.end())
				{
					continue;
				}

				for (const Point& point : cell->second)
				{
					const float deltaX = point.x - position.x;
					const float deltaZ = point.z - position.z;
					if (deltaX * deltaX + deltaZ * deltaZ <= radiusSquared && ++count >= limit)
					{
						return count;
					}
				}
			}
		}

		return count;
	}

	int32 PlayerDensityGrid::ToCell(const float coordinate) const
	{
		// Far beyond any map, but a cast of a larger value would be undefined
		constexpr float MaxCell = 1000000.0f;
		return static_cast<int32>(std::clamp(std::floor(coordinate / m_radius), -MaxCell, MaxCell));
	}

	uint64 PlayerDensityGrid::ToKey(const int32 cellX, const int32 cellZ)
	{
		return (static_cast<uint64>(static_cast<uint32>(cellX)) << 32) | static_cast<uint32>(cellZ);
	}
}

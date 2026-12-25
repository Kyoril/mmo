// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "solid_visibility_grid.h"

#include "visibility_tile.h"
#include "game/constants.h"
#include "log/default_log_levels.h"

#include <algorithm>

namespace mmo
{
	
	namespace constants
	{
		static const size_t MapZonesInParallel = 16;
	}

	namespace
	{
		size_t GetVisibilityGridLength(size_t worldWidth, float tileWidth)
		{
			return std::max<size_t>(1,
			                        static_cast<size_t>(static_cast<float>(worldWidth) * constants::MapWidth / tileWidth));
		}
	}

	SolidVisibilityGrid::SolidVisibilityGrid(const TileIndex2D &worldSize)
		: VisibilityGrid()
		, m_tiles(
			GetVisibilityGridLength(worldSize[0], constants::MapWidth / static_cast<float>(constants::MapZonesInParallel)), 
			GetVisibilityGridLength(worldSize[1], constants::MapWidth / static_cast<float>(constants::MapZonesInParallel)))
	{
	}

	SolidVisibilityGrid::~SolidVisibilityGrid() = default;

	VisibilityTile *SolidVisibilityGrid::GetTile(const TileIndex2D &position)
	{
		if ((position[0] >= 0) &&
		        (position[0] < static_cast<TileIndex>(m_tiles.GetWidth()) &&
		         (position[1] >= 0) &&
		         (position[1] < static_cast<TileIndex>(m_tiles.GetHeight()))))
		{
			if (VisibilityTile* existing = m_tiles.Find(position[0], position[1]))
			{
				return existing;
			}

			VisibilityTile& tile = m_tiles.GetOrCreate(position[0], position[1]);
			tile.SetPosition(position);
			return &tile;
		}

		return nullptr;
	}

	void SolidVisibilityGrid::ForEachExistingTile(const std::function<void(VisibilityTile&)>& handler)
	{
		m_tiles.ForEach(handler);
	}

	VisibilityTile &SolidVisibilityGrid::RequireTile(const TileIndex2D &position)
	{
		ASSERT(m_tiles.GetWidth());
		ASSERT(m_tiles.GetHeight());

		// Grid only ASSERTs its bounds, so an index from a bad position would write past the tile
		// storage in release builds. Land on the nearest edge tile instead.
		const TileIndex2D clamped(
			std::clamp<TileIndex>(position[0], 0, static_cast<TileIndex>(m_tiles.GetWidth()) - 1),
			std::clamp<TileIndex>(position[1], 0, static_cast<TileIndex>(m_tiles.GetHeight()) - 1));
		if (clamped != position)
		{
			ELOG("RequireTile: tile index (" << position[0] << ", " << position[1] << ") is outside the visibility grid, clamped");
		}

		return *GetTile(clamped);
	}
}

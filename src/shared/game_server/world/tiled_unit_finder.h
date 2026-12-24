// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "tile_index.h"
#include "unit_finder.h"
#include "base/sparse_grid.h"
#include "base/signal.h"

namespace mmo
{
	class TiledUnitFinder final : public UnitFinder
	{
	public:
		explicit TiledUnitFinder(float tileWidth);

	public:
		void AddUnit(GameUnitS& findable) override;
		void RemoveUnit(GameUnitS& findable) override;
		void UpdatePosition(GameUnitS& updated, const Vector3& previousPos) override;
		void FindUnits(const Circle& shape, const std::function<bool(GameUnitS&)>& resultHandler) override;
		std::unique_ptr<UnitWatcher> WatchUnits(const Circle& shape, std::function<bool(GameUnitS&, bool)> visibilityChanged) override;
		bool IsInBounds(const Vector3& position) const override;

		/// @brief Number of tiles that exist, which is what the memory of the finder depends on.
		[[nodiscard]] size_t GetTileCount() const { return m_grid.GetCount(); }

	private:

		class TiledUnitWatcher;
		class Tile;

		struct UnitRecord
		{
			scoped_connection moved;
			Tile* lastTile;
		};

		typedef std::unordered_map<GameUnitS*, std::unique_ptr<UnitRecord>> UnitRecordsByIdentity;

		/// Tiles exist where a unit is or was, or where someone watches for units.
		SparseGrid<Tile> m_grid;
		UnitRecordsByIdentity m_units;
		const float m_tileWidth;

		/// @brief Gets the tile at a position inside the grid and creates it if it does not exist.
		Tile& GetTile(const TileIndex2D& position);

		//const Tile &getTile(const TileIndex2D &position) const;

		/// Maps one planar coordinate onto a tile index, clamped to [0, gridLength).
		/// @return false if the coordinate lies outside the grid or is not finite.
		bool ToTileIndex(float coordinate, size_t gridLength, TileIndex& outIndex) const;

		/// @return The tile index of a planar point, clamped to the grid.
		TileIndex2D GetTilePosition(const Vector<float, 2>& point) const;

		Tile& GetUnitsTile(const GameUnitS& findable);

		void OnUnitMoved(GameUnitS& findable);

		UnitRecord& RequireRecord(GameUnitS& findable);
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <unordered_map>
#include <vector>

namespace mmo
{
	/// A snapshot of player positions which answers "how many players are around here" by looking at a
	/// few grid cells instead of at every player.
	class PlayerDensityGrid final
	{
	public:
		/// Creates an empty grid.
		/// @param radius The radius of all queries, which is also the size of a cell.
		explicit PlayerDensityGrid(float radius);

		/// Removes all players. Keeps allocated memory for the next snapshot.
		void Clear();

		/// Adds a player. Positions which are not finite are ignored.
		void Add(const Vector3& position);

		/// Counts the players within the radius around a position. The height is ignored.
		/// @param position The center of the query.
		/// @param limit Counting stops at this number.
		/// @return The number of players, at most limit.
		[[nodiscard]] uint32 CountNear(const Vector3& position, uint32 limit) const;

	private:
		struct Point
		{
			float x;
			float z;
		};

		/// Gets the cell index of a coordinate.
		[[nodiscard]] int32 ToCell(float coordinate) const;

		/// Combines both cell indices into a map key.
		static uint64 ToKey(int32 cellX, int32 cellZ);

	private:
		float m_radius;
		std::unordered_map<uint64, std::vector<Point>> m_cells;
	};
}

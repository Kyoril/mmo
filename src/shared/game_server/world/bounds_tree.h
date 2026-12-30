// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/aabb.h"

#include <array>
#include <vector>

namespace mmo
{
	/// @brief Finds which of many boxes touch an area without looking at all of them.
	/// @details A binary tree over boxes that never change. It answers with the indices of the boxes as they were given
	/// to Build, each at most once and in no particular order.
	class BoundsTree final
	{
	public:
		/// @brief Builds the tree, replacing what it held.
		void Build(const std::vector<AABB>& bounds);

		/// @brief Number of boxes in the tree.
		[[nodiscard]] size_t GetCount() const { return m_entries.size(); }

		/// @brief Calls a function with the index of every box that touches the area.
		/// @param visit Returns false to end the search.
		/// @returns false if the function ended the search.
		template <class Visitor>
		bool Visit(const AABB& area, const Visitor& visit) const
		{
			if (m_nodes.empty())
			{
				return true;
			}

			// The tree is split in halves, so its depth is far below this for any number of boxes.
			std::array<uint32, 64> pending;
			size_t pendingCount = 0;
			pending[pendingCount++] = 0;
			while (pendingCount > 0)
			{
				const Node& node = m_nodes[pending[--pendingCount]];
				if (!Touches(node.bounds, area))
				{
					continue;
				}

				if (node.count == 0)
				{
					pending[pendingCount++] = node.first;
					pending[pendingCount++] = node.first + 1;
					continue;
				}

				for (uint32 i = node.first; i < node.first + node.count; ++i)
				{
					if (Touches(m_entries[i].bounds, area) && !visit(m_entries[i].index))
					{
						return false;
					}
				}
			}
			return true;
		}

	private:
		struct Entry
		{
			AABB bounds;
			uint32 index = 0;
		};

		struct Node
		{
			AABB bounds;

			/// The first entry of a leaf, otherwise the first of the two children, which lie next to each other.
			uint32 first = 0;

			/// Number of entries of a leaf, 0 for an inner node.
			uint32 count = 0;
		};

		[[nodiscard]] static bool Touches(const AABB& a, const AABB& b)
		{
			return a.min.x <= b.max.x && a.max.x >= b.min.x && a.min.z <= b.max.z && a.max.z >= b.min.z && a.min.y <= b.max.y && a.max.y >= b.min.y;
		}

		void BuildNode(uint32 nodeIndex, uint32 begin, uint32 end);

	private:
		static constexpr uint32 MaxLeafEntries = 4;

		/// The boxes, those of a leaf next to each other.
		std::vector<Entry> m_entries;
		std::vector<Node> m_nodes;
	};
}

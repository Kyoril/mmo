// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <memory>
#include <vector>

namespace mmo
{
	class GameItemS;

	/// An item that keeps existing after the sort, with the stack count it ends up with.
	struct SortedItem
	{
		std::shared_ptr<GameItemS> item;
		uint32 stackCount;
	};

	/// The outcome of sorting a set of items. Nothing is changed until the inventory applies it.
	struct InventorySortPlan
	{
		/// The remaining items in their new order.
		std::vector<SortedItem> items;

		/// Items whose whole stack was moved into other stacks.
		std::vector<std::shared_ptr<GameItemS>> merged;
	};

	/// Whether the stacks of two items may be put together without changing what the player owns:
	/// same entry and same instance state (bound flag, creator, durability, spell charges).
	[[nodiscard]] bool CanStackTogether(const GameItemS& a, const GameItemS& b);

	/// Plans a sort: equal items are stacked up, then everything is ordered by item class, subclass,
	/// quality, item level and entry.
	[[nodiscard]] InventorySortPlan PlanInventorySort(std::vector<std::shared_ptr<GameItemS>> items);

	/// Checks that a plan neither creates nor loses anything: the total count per entry is the same,
	/// and every item occurs exactly once.
	[[nodiscard]] bool IsSortPlanLossless(const std::vector<std::shared_ptr<GameItemS>>& items, const InventorySortPlan& plan);
}

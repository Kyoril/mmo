// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <vector>

namespace mmo
{
	struct ItemInfo;

	/// An item of the open loot window.
	struct LootWindowItem
	{
		/// The server's loot slot. Not the position in the received list: the server leaves out what is
		/// already looted, so a corpse opened again can start with slot 1.
		uint8 slot = 0;
		uint32 itemId = 0;
		uint32 displayId = 0;

		/// Number of items, 0 once the slot was looted.
		uint32 count = 0;
		uint8 lootType = 0;
		const ItemInfo* itemInfo = nullptr;
	};

	/// Finds the item the server keeps in one of its loot slots.
	/// @param items The items of the open loot window.
	/// @param serverSlot The server's loot slot.
	/// @returns nullptr if the slot is not part of the window.
	inline LootWindowItem* FindLootItemByServerSlot(std::vector<LootWindowItem>& items, const uint32 serverSlot)
	{
		for (LootWindowItem& item : items)
		{
			if (item.slot == serverSlot)
			{
				return &item;
			}
		}

		return nullptr;
	}

	/// Gets the server's loot slot of an item shown in the loot window.
	/// @param items The items of the open loot window.
	/// @param position 1-based position among the items which are still there (money not counted).
	/// @returns The server's loot slot, or -1 if there is no item at this position.
	inline int32 GetServerLootSlot(const std::vector<LootWindowItem>& items, const int32 position)
	{
		int32 shown = 0;
		for (const LootWindowItem& item : items)
		{
			if (item.itemInfo && item.count > 0 && ++shown == position)
			{
				return item.slot;
			}
		}

		return -1;
	}
}

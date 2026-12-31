// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "bot_core/bot_inventory.h"
#include "bot_core/bot_object_manager.h"

#include "game/item.h"

using namespace mmo;

namespace
{
	constexpr uint32 BagEntry = 9;
	constexpr uint32 ClothEntry = 68;

	/// Puts a bag with four slots into a bag slot, with a stack of cloth in its second slot.
	void AddBag(BotObjectManager& objects, const uint8 bagSlot, const uint64 bagGuid, const uint32 clothCount)
	{
		BotItemState cloth;
		cloth.guid = bagGuid + 1;
		cloth.entry = ClothEntry;
		cloth.stackCount = clothCount;
		objects.SetItem(cloth);

		BotItemState bag;
		bag.guid = bagGuid;
		bag.entry = BagEntry;
		bag.numSlots = 4;
		bag.slots = { 0, cloth.guid, 0, 0 };
		objects.SetItem(bag);
		objects.SetSelfInventorySlot(bagSlot, bagGuid);
	}
}

TEST_CASE("A bot finds the items in its additional bags and its realm bags", "[bot_inventory]")
{
	BotObjectManager objects;
	AddBag(objects, player_inventory_slots::Start, 10, 1);
	AddBag(objects, player_extra_bag_slots::End - 1, 20, 2);
	AddBag(objects, player_realm_bag_slots::End - 1, 30, 4);

	const BotInventory inventory = BotInventory::Snapshot(objects);

	CHECK(inventory.CountInBags(ClothEntry) == 7);
	REQUIRE(inventory.GetItems().size() == 3);
	CHECK(inventory.GetItems()[1].GetAbsoluteSlot() == ((player_extra_bag_slots::End - 1) << 8 | 1));
	CHECK(inventory.GetItems()[2].GetAbsoluteSlot() == ((player_realm_bag_slots::End - 1) << 8 | 1));

	// Nothing is stored in a realm bag by itself, so its free slots are no room for loot.
	CHECK(inventory.GetTotalSlots() == player_inventory_pack_slots::Count_ + 8);
	CHECK(inventory.GetFreeSlots() == player_inventory_pack_slots::Count_ + 6);
}

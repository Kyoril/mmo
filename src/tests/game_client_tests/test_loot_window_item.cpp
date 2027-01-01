// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "game/item.h"
#include "mmo_client/systems/loot_window_item.h"

using namespace mmo;

namespace
{
	const ItemInfo s_itemInfo{};

	LootWindowItem ItemInSlot(const uint8 slot, const uint32 itemId)
	{
		LootWindowItem item;
		item.slot = slot;
		item.itemId = itemId;
		item.count = 1;
		item.itemInfo = &s_itemInfo;
		return item;
	}
}

TEST_CASE("The items of a fresh corpse are requested by their server slot", "[loot_window_item]")
{
	std::vector<LootWindowItem> items{ ItemInSlot(0, 100), ItemInSlot(1, 101) };
	CHECK(GetServerLootSlot(items, 1) == 0);
	CHECK(GetServerLootSlot(items, 2) == 1);
	CHECK(GetServerLootSlot(items, 0) == -1);
	CHECK(GetServerLootSlot(items, 3) == -1);

	// Looted while the window is open: the next item moves up, its server slot stays.
	items[0].count = 0;
	items[0].itemInfo = nullptr;
	CHECK(GetServerLootSlot(items, 1) == 1);
	CHECK(GetServerLootSlot(items, 2) == -1);
}

TEST_CASE("The items of a corpse opened again are requested by their server slot", "[loot_window_item]")
{
	// Slots 0 and 2 were looted before the window was closed, so the server does not send them again.
	std::vector<LootWindowItem> items{ ItemInSlot(1, 101), ItemInSlot(3, 103) };
	CHECK(GetServerLootSlot(items, 1) == 1);
	CHECK(GetServerLootSlot(items, 2) == 3);

	LootWindowItem* first = FindLootItemByServerSlot(items, 1);
	REQUIRE(first != nullptr);
	CHECK(first->itemId == 101);

	LootWindowItem* second = FindLootItemByServerSlot(items, 3);
	REQUIRE(second != nullptr);
	CHECK(second->itemId == 103);

	CHECK(FindLootItemByServerSlot(items, 0) == nullptr);
	CHECK(FindLootItemByServerSlot(items, 2) == nullptr);
}

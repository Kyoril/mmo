// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/item_storage.h"

using namespace mmo;

namespace
{
	uint16 MainSlot(const uint16 slot)
	{
		return (player_inventory_slots::Bag_0 << 8) | slot;
	}

	uint16 InBag(const uint16 bag, const uint16 slot)
	{
		return (bag << 8) | slot;
	}
}

// A server build from before the additional bags deletes and rewrites everything that is stored with the character.
TEST_CASE("Items of additional bags and realm bags are stored apart from the others", "[item_storage]")
{
	CHECK(GetItemStorage(MainSlot(5)) == ItemStorage::Character);
	CHECK(GetItemStorage(MainSlot(player_glider_slots::Slot)) == ItemStorage::Character);
	CHECK(GetItemStorage(InBag(player_inventory_slots::Start, 3)) == ItemStorage::Character);
	CHECK(GetItemStorage(InBag(player_bank_bag_slots::Start, 3)) == ItemStorage::Character);

	for (uint16 slot = 87; slot <= 90; ++slot)
	{
		CHECK(GetItemStorage(MainSlot(slot)) == ItemStorage::ExtraBags);
		CHECK(GetItemStorage(InBag(slot, 0)) == ItemStorage::ExtraBags);
		CHECK(GetItemStorage(InBag(slot, 35)) == ItemStorage::ExtraBags);
	}
	for (uint16 slot = 91; slot <= 94; ++slot)
	{
		CHECK(GetItemStorage(MainSlot(slot)) == ItemStorage::RealmBags);
		CHECK(GetItemStorage(InBag(slot, 0)) == ItemStorage::RealmBags);
		CHECK(GetItemStorage(InBag(slot, 35)) == ItemStorage::RealmBags);
	}
}

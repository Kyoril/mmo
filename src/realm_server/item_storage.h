// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/item.h"

namespace mmo
{
	/// Where the database keeps an item.
	enum class ItemStorage : uint8
	{
		/// `character_items`
		Character,

		/// `character_extra_bag_items`
		ExtraBags,

		/// `account_bag_items`
		RealmBags
	};

	/// Gets where an item is stored. A bag is stored together with its content.
	/// @param slot The absolute slot of the item.
	constexpr ItemStorage GetItemStorage(const uint16 slot)
	{
		const uint8 bag = static_cast<uint8>(slot >> 8);
		const uint8 bagSlot = bag == player_inventory_slots::Bag_0 ? static_cast<uint8>(slot & 0xFF) : bag;
		if (bagSlot >= player_extra_bag_slots::Start && bagSlot < player_extra_bag_slots::End)
		{
			return ItemStorage::ExtraBags;
		}
		if (bagSlot >= player_realm_bag_slots::Start && bagSlot < player_realm_bag_slots::End)
		{
			return ItemStorage::RealmBags;
		}
		return ItemStorage::Character;
	}
}

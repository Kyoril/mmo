// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Helpers of the weapon requirement tests: item entries and equipping them on a test player.

#pragma once

#include "game_server/inventory.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "game/guid_utils.h"
#include "game/item.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/project.h"

namespace mmo::weapon_tests
{
	constexpr uint32 ClassWeapon = 1;
	constexpr uint32 ClassArmor = 2;
	constexpr uint32 SubSpear = 28;
	constexpr uint32 SubTwoHandSword = 2;
	constexpr uint32 SpearProficiency = 15;

	/// Adds an item entry of the given class and subclass to the project.
	inline proto::ItemEntry* AddEquipItem(proto::Project& project, const uint32 id, const uint32 itemClass, const uint32 subclass, const uint32 requiredProficiency = 0)
	{
		auto* item = project.items.add(id);
		item->set_name("Test Item");
		item->set_itemclass(itemClass);
		item->set_subclass(subclass);
		item->set_inventorytype(inventory_type::Weapon);
		if (requiredProficiency != 0)
		{
			item->set_requiredproficiency(requiredProficiency);
		}
		return item;
	}

	/// Puts an item of the entry into an equipment slot of the player.
	inline void Equip(GamePlayerS& player, const proto::Project& project, const proto::ItemEntry& entry, const uint8 equipmentSlot)
	{
		auto item = std::make_shared<GameItemS>(project, entry);
		item->Initialize();
		item->Set<uint64>(object_fields::Guid, CreateEntryGUID(2000 + equipmentSlot, entry.id(), GuidType::Item));
		player.GetInventory().AddItemToSlot(item, InventorySlot::FromRelative(player_inventory_slots::Bag_0, equipmentSlot).GetAbsolute());
	}
}

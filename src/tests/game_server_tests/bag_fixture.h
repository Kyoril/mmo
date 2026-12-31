// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Shared fixture of the tests that move items through the backpack, bags, bank and realm bags.

#pragma once

#include "catch.hpp"

#include "persistent_pet_fixture.h"

#include "game/inventory_fields.h"
#include "game_server/inventory.h"
#include "game_server/inventory_command_factory.h"
#include "game_server/inventory_types.h"
#include "game_server/objects/game_bag_s.h"
#include "game_server/objects/game_item_s.h"

#include <map>
#include <set>

namespace mmo::bag_tests
{
	inline constexpr uint32 ClothId = 900;
	inline constexpr uint32 SwordId = 901;
	inline constexpr uint32 BagId = 902;
	inline constexpr uint32 QuiverId = 903;
	inline constexpr uint32 PotionId = 904;
	inline constexpr uint32 TwoHanderId = 905;

	inline constexpr uint8 Main = player_inventory_slots::Bag_0;
	inline constexpr uint8 Pack = player_inventory_pack_slots::Start;
	inline constexpr uint8 FirstBagBar = player_inventory_slots::Start;

	inline InventorySlot Slot(const uint8 bag, const uint8 slot)
	{
		return InventorySlot::FromRelative(bag, slot);
	}

	/// A player in a world with items, and checks that every slot and every counter adds up.
	struct BagFixture : pet_tests::PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> player;
		Inventory* inventory = nullptr;

		BagFixture()
		{
			AddItem(ClothId, 20, inventory_type::NonEquip, 7);
			AddItem(SwordId, 1, inventory_type::MainHandWeapon, 2);
			AddItem(BagId, 1, inventory_type::Bag, 1)->set_containerslots(6);
			AddItem(QuiverId, 1, inventory_type::Quiver, 1)->set_containerslots(6);
			AddItem(PotionId, 5, inventory_type::NonEquip, 0);
			AddItem(TwoHanderId, 1, inventory_type::TwoHandedWeapon, 2);

			player = SpawnPlayer();
			inventory = &player->GetInventory();
		}

		proto::ItemEntry* AddItem(const uint32 id, const uint32 maxStack, const uint32 inventoryType, const uint32 itemClass)
		{
			auto* entry = project.items.add(id);
			entry->set_name("Item " + std::to_string(id));
			entry->set_maxstack(maxStack);
			entry->set_inventorytype(inventoryType);
			entry->set_itemclass(itemClass);
			entry->set_sellprice(10);
			return entry;
		}

		void Give(const uint32 id, const uint16 count)
		{
			REQUIRE(inventory->CreateItems(*project.items.getById(id), count) == inventory_change_failure::Okay);
		}

		std::shared_ptr<GameItemS> At(const InventorySlot slot) const
		{
			return inventory->GetItemAtSlot(slot.GetAbsolute());
		}

		InventoryResult<void> Swap(const InventorySlot from, const InventorySlot to) const
		{
			return inventory->GetCommandFactory().CreateSwapItems(from, to)->Execute();
		}

		InventoryResult<void> Split(const InventorySlot from, const InventorySlot to, const uint16 count) const
		{
			return inventory->GetCommandFactory().CreateSplitStack(from, to, count)->Execute();
		}

		InventoryResult<void> Sort() const
		{
			return inventory->GetCommandFactory().CreateSortInventory()->Execute();
		}

		/// The largest bag has 36 slots. An item beyond is found all the same, because then the item counter does not add up.
		static constexpr uint8 CheckedSlotsPerBag = 40;

		/// Every slot a player can own items in, buyback excluded.
		static std::vector<InventorySlot> OwnedSlots()
		{
			std::vector<InventorySlot> slots;
			for (uint32 absolute = 0; absolute <= 0xFFFF; ++absolute)
			{
				const InventorySlot slot = InventorySlot::FromAbsolute(static_cast<uint16>(absolute));
				if (slot.IsMovable() && (slot.GetBag() == Main || slot.GetSlot() < CheckedSlotsPerBag))
				{
					slots.push_back(slot);
				}
			}
			return slots;
		}

		/// Counts what really lies in the slots and checks all bookkeeping against it.
		std::map<uint32, uint32> CountAndVerify() const
		{
			static const std::vector<InventorySlot> slots = OwnedSlots();

			std::map<uint32, uint32> counts;
			std::set<uint64> guids;
			for (const InventorySlot slot : slots)
			{
				const auto item = At(slot);
				const uint64 guid = item ? item->GetGuid() : 0;

				// What the client is told must match what the server has. A slot outside of any bag holds nothing.
				uint64 shownGuid = 0;
				if (slot.GetBag() == Main)
				{
					shownGuid = player->Get<uint64>(GetInventorySlotField(slot.GetSlot()));
				}
				else if (const auto bag = inventory->GetBagAtSlot(Slot(Main, slot.GetBag()).GetAbsolute()); bag && slot.GetSlot() < bag->GetSlotCount())
				{
					shownGuid = bag->Get<uint64>(object_fields::Slot_1 + slot.GetSlot() * 2);
				}

				// The random tests get here millions of times. In Debug the macros of Catch took most of their minutes,
				// so they only run for a slot that is wrong or holds an item.
				if (shownGuid != guid)
				{
					CAPTURE(slot.GetAbsolute());
					REQUIRE(shownGuid == guid);
				}

				if (!item)
				{
					continue;
				}

				CAPTURE(slot.GetAbsolute());
				REQUIRE(guids.insert(guid).second);
				REQUIRE(item->GetStackCount() >= 1);
				REQUIRE(item->GetStackCount() <= item->GetEntry().maxstack());
				counts[item->GetEntry().id()] += item->GetStackCount();
			}

			for (const uint32 id : { ClothId, SwordId, BagId, QuiverId, PotionId, TwoHanderId })
			{
				REQUIRE(inventory->GetItemCount(id) == counts[id]);
			}
			return counts;
		}
	};
}

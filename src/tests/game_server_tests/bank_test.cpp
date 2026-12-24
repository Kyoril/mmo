// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game/bank.h"
#include "game/item.h"
#include "game/object_type_id.h"
#include "game_server/inventory.h"
#include "game_server/inventory_types.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "game/inventory_fields.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include <vector>

using namespace mmo;

namespace
{
	/// Build a minimal GamePlayerS with a class entry so SetLevel() works.
	std::shared_ptr<GamePlayerS> MakeBankTestPlayer(proto::Project& project, TimerQueue& timers)
	{
		auto* cls = project.classes.getById(1);
		if (!cls)
		{
			cls = project.classes.add(1);
			if (cls)
			{
				cls->set_powertype(proto::ClassEntry_PowerType_MANA);
				for (uint32 i = 0; i < 2; ++i)
				{
					auto* lbv = cls->add_levelbasevalues();
					lbv->set_health(100);
					lbv->set_mana(100);
					lbv->add_attributes(10);
					lbv->add_attributes(10);
					lbv->add_attributes(10);
					lbv->add_attributes(10);
					lbv->add_attributes(10);
				}
			}
		}

		auto player = std::make_shared<GamePlayerS>(project, timers);
		player->Initialize();
		if (cls)
		{
			player->SetClass(*cls);
		}
		player->SetLevel(1);
		return player;
	}
}

TEST_CASE("Inventory - IsValidSlot handles bank slots", "[bank]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;

	const auto player = MakeBankTestPlayer(project, timers);
	const Inventory& inventory = player->GetInventory();

	proto::ItemEntry weapon;
	weapon.set_inventorytype(inventory_type::Weapon);

	proto::ItemEntry bag;
	bag.set_inventorytype(inventory_type::Bag);

	SECTION("Bank item slots accept any item")
	{
		const uint16 bankSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_bank_item_slots::Start).GetAbsolute();
		REQUIRE(inventory.IsValidSlot(bankSlot, weapon) == inventory_change_failure::Okay);
		REQUIRE(inventory.IsValidSlot(bankSlot, bag) == inventory_change_failure::Okay);
	}

	SECTION("Bank bag slots reject non-bags")
	{
		player->Set<uint32>(object_fields::BankBagSlotCount, 7);

		const uint16 bankBagSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_bank_bag_slots::Start).GetAbsolute();
		REQUIRE(inventory.IsValidSlot(bankBagSlot, weapon) == inventory_change_failure::NotABag);
	}

	SECTION("Bank bag slots must be purchased")
	{
		const uint16 bankBagSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_bank_bag_slots::Start).GetAbsolute();
		REQUIRE(inventory.IsValidSlot(bankBagSlot, bag) == inventory_change_failure::MustPurchaseThatBagSlot);

		player->Set<uint32>(object_fields::BankBagSlotCount, 1);
		REQUIRE(inventory.IsValidSlot(bankBagSlot, bag) == inventory_change_failure::Okay);

		const uint16 secondBankBagSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_bank_bag_slots::Start + 1).GetAbsolute();
		REQUIRE(inventory.IsValidSlot(secondBankBagSlot, bag) == inventory_change_failure::MustPurchaseThatBagSlot);
	}
}

TEST_CASE("Bank - GetBankBagSlotPrice", "[bank]")
{
	SECTION("Prices increase for the first slots")
	{
		REQUIRE(GetBankBagSlotPrice(0) > 0);
		REQUIRE(GetBankBagSlotPrice(1) > GetBankBagSlotPrice(0));
		REQUIRE(GetBankBagSlotPrice(2) > GetBankBagSlotPrice(1));
	}

	SECTION("Every purchasable slot has a price")
	{
		for (uint8 i = 0; i < player_bank_bag_slots::Count_; ++i)
		{
			REQUIRE(GetBankBagSlotPrice(i) > 0);
		}
	}

	SECTION("Out of range slot indices have no price")
	{
		REQUIRE(GetBankBagSlotPrice(player_bank_bag_slots::Count_) == 0);
		REQUIRE(GetBankBagSlotPrice(0xFF) == 0);
	}
}

namespace
{
	/// A player in a world, which generates the item ids, with one stackable item entry.
	struct ItemRemovalFixture : pet_tests::PersistentPetFixture
	{
		ItemRemovalFixture()
		{
			entry = project.items.add(50);
			entry->set_name("Linen");
			entry->set_maxstack(20);
			player = SpawnPlayer();
		}

		static uint16 Slot(const uint8 slot)
		{
			return InventorySlot::FromRelative(player_inventory_slots::Bag_0, slot).GetAbsolute();
		}

		/// Puts a stack into a slot.
		void Store(const uint8 slot, const uint16 count)
		{
			// As if the character had just logged in with it
			ItemData data;
			data.entry = entry->id();
			data.slot = Slot(slot);
			data.stackCount = count;
			Items().AddRealmData(data);

			std::vector<GameObjectS*> items;
			Items().ConstructFromRealmData(items);
			REQUIRE(items.size() == 1);
		}

		Inventory& Items() { return player->GetInventory(); }

		proto::ItemEntry* entry = nullptr;
		std::shared_ptr<GamePlayerS> player;
	};
}

TEST_CASE_METHOD(ItemRemovalFixture, "Items in the bank are really taken when they pay for something", "[bank]")
{
	Store(player_bank_item_slots::Start, 10);
	REQUIRE(Items().GetItemCount(entry->id()) == 10);

	// They count as owned, so a craft or a quest accepts them. They used to stay in the bank then.
	REQUIRE(Items().RemoveItems(*entry, 4) == inventory_change_failure::Okay);
	CHECK(Items().GetItemCount(entry->id()) == 6);
	REQUIRE(Items().GetItemAtSlot(Slot(player_bank_item_slots::Start)));
	CHECK(Items().GetItemAtSlot(Slot(player_bank_item_slots::Start))->GetStackCount() == 6);

	SECTION("More than there is takes nothing")
	{
		CHECK(Items().RemoveItems(*entry, 7) != inventory_change_failure::Okay);
		CHECK(Items().GetItemCount(entry->id()) == 6);
	}

	SECTION("What is carried goes first")
	{
		Store(player_inventory_pack_slots::Start, 5);
		REQUIRE(Items().RemoveItems(*entry, 5) == inventory_change_failure::Okay);
		CHECK_FALSE(Items().GetItemAtSlot(Slot(player_inventory_pack_slots::Start)));
		CHECK(Items().GetItemAtSlot(Slot(player_bank_item_slots::Start))->GetStackCount() == 6);
	}

	SECTION("Removing all of them leaves none in the bank")
	{
		Store(player_inventory_pack_slots::Start, 5);
		REQUIRE(Items().RemoveItems(*entry, 0) == inventory_change_failure::Okay);
		CHECK(Items().GetItemCount(entry->id()) == 0);
		CHECK_FALSE(Items().GetItemAtSlot(Slot(player_bank_item_slots::Start)));
	}

	SECTION("Sold items are not taken again")
	{
		REQUIRE(Items().RemoveItem(Slot(player_bank_item_slots::Start), 0, true) == inventory_change_failure::Okay);
		REQUIRE(Items().GetItemCount(entry->id()) == 0);
		CHECK(Items().RemoveItems(*entry, 1) != inventory_change_failure::Okay);
		CHECK(Items().GetBuyBackItem(0));
	}
}

TEST_CASE_METHOD(ItemRemovalFixture, "A worn item that is removed is not shown any longer", "[bank]")
{
	const uint8 slot = player_equipment_slots::Chest;
	Store(slot, 1);
	player->Set<uint32>(GetVisibleItemField(slot), entry->id());

	REQUIRE(Items().RemoveItem(Slot(slot)) == inventory_change_failure::Okay);
	CHECK(player->Get<uint32>(GetVisibleItemField(slot)) == 0);
}

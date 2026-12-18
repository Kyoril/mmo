// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Moving an item onto another one of the same kind: unstackable items trade places, stackable
// ones merge.

#include "game_server/inventory.h"
#include "game_server/inventory_command_factory.h"
#include "game_server/inventory_types.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "test_unit_factory.h"
#include "base/timer_queue.h"
#include "asio/io_service.hpp"

#include "catch.hpp"

using namespace mmo;

namespace
{
	const InventorySlot ChestSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Chest);
	const InventorySlot FirstPackSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_inventory_pack_slots::Start);
	const InventorySlot SecondPackSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_inventory_pack_slots::Start + 1);

	std::shared_ptr<GameItemS> MakeItem(proto::Project& project, const proto::ItemEntry& entry, const uint64 guidCounter, const uint32 stacks = 1)
	{
		auto item = std::make_shared<GameItemS>(project, entry);
		item->Initialize();
		item->Set<uint64>(object_fields::Guid, CreateEntryGUID(guidCounter, entry.id(), GuidType::Item));
		item->Set<uint32>(object_fields::StackCount, stacks);
		return item;
	}
}

TEST_CASE("Equipping armor over a worn piece of the same item swaps the two", "[swap_items]")
{
	// An unset stack size counts as unstackable, just like 1.
	const uint32 maxStack = GENERATE(0u, 1u);

	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	auto* entry = project.items.add(200);
	entry->set_name("Test Chest");
	entry->set_maxstack(maxStack);
	entry->set_inventorytype(inventory_type::Chest);

	auto player = test::MakeUnit(project, timers);
	player->Set<uint64>(object_fields::Guid, 1);
	Inventory& inventory = player->GetInventory();

	const auto worn = MakeItem(project, *entry, 1);
	const auto carried = MakeItem(project, *entry, 2);
	inventory.AddItemToSlot(worn, ChestSlot.GetAbsolute());
	inventory.AddItemToSlot(carried, FirstPackSlot.GetAbsolute());

	const auto result = inventory.GetCommandFactory().CreateSwapItems(FirstPackSlot, ChestSlot)->Execute();

	CHECK(result.IsSuccess());
	CHECK(inventory.GetItemAtSlot(ChestSlot.GetAbsolute()) == carried);
	CHECK(inventory.GetItemAtSlot(FirstPackSlot.GetAbsolute()) == worn);
}

TEST_CASE("Moving a stackable item onto the same item still merges the stacks", "[swap_items]")
{
	asio::io_service io;
	TimerQueue timers(io);
	proto::Project project;
	auto* entry = project.items.add(201);
	entry->set_name("Test Cloth");
	entry->set_maxstack(20);
	entry->set_inventorytype(inventory_type::NonEquip);

	auto player = test::MakeUnit(project, timers);
	player->Set<uint64>(object_fields::Guid, 1);
	Inventory& inventory = player->GetInventory();

	inventory.AddItemToSlot(MakeItem(project, *entry, 1, 5), FirstPackSlot.GetAbsolute());
	const auto target = MakeItem(project, *entry, 2, 10);
	inventory.AddItemToSlot(target, SecondPackSlot.GetAbsolute());

	const auto result = inventory.GetCommandFactory().CreateSwapItems(FirstPackSlot, SecondPackSlot)->Execute();

	CHECK(result.IsSuccess());
	CHECK(inventory.GetItemAtSlot(SecondPackSlot.GetAbsolute()) == target);
	CHECK(target->GetStackCount() == 15);
	CHECK_FALSE(inventory.GetItemAtSlot(FirstPackSlot.GetAbsolute()));
}

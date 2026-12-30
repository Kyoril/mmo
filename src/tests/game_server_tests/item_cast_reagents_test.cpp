// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Items whose use turns several of the same item into something better (three leather scraps into
// one light leather) are their own reagent: paying for the cast can destroy the very stack it was
// started from. The cast has to survive that, and it must never take the reagents without giving
// the result.

#include "catch.hpp"

#include "game/spell.h"
#include "game/spell_target_map.h"
#include "game_server/condition_mgr.h"
#include "game_server/inventory.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"
#include "test_unit_factory.h"

#include <chrono>
#include <map>
#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 ScrapItem = 1;
	constexpr uint32 LeatherItem = 2;
	constexpr uint32 FillerItem = 3;
	constexpr uint32 CombineSpell = 1;
	constexpr uint16 ScrapsPerLeather = 3;
	constexpr uint32 CastTime = 20;

	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct ItemCastFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NullTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		WorldInstance* world = nullptr;

		proto::ItemEntry* scrap = nullptr;
		proto::SpellEntry* combine = nullptr;
		std::shared_ptr<GamePlayerS> player;

		ItemCastFixture()
		{
			scrap = AddItem(ScrapItem, "Scrap", 20);
			AddItem(LeatherItem, "Leather", 20);
			AddItem(FillerItem, "Filler", 1);

			auto* use = scrap->add_spells();
			use->set_spell(CombineSpell);
			use->set_trigger(item_spell_trigger::OnUse);
			use->set_charges(0);

			combine = project.spells.add(CombineSpell);
			combine->set_name("Combine");
			combine->add_attributes(0);
			combine->add_attributes(0);
			auto* reagent = combine->add_reagents();
			reagent->set_item(ScrapItem);
			reagent->set_count(ScrapsPerLeather);
			auto* effect = combine->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::CreateItem);
			effect->set_targeta(spell_effect_targets::Caster);
			effect->set_itemtype(LeatherItem);
			effect->set_basepoints(1);

			// No map files exist for this directory: no nav mesh, no collision.
			auto* map = project.maps.add(0);
			map->set_name("Item Cast Test");
			map->set_directory("Worlds/__item_cast_test__/__item_cast_test__");

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);

			player = test::MakeUnit(project, timers);
			player->Set<uint64>(object_fields::Guid, 0x4000, false);
			world->AddGameObject(*player);
		}

		~ItemCastFixture()
		{
			io.stop();
		}

		proto::ItemEntry* AddItem(const uint32 id, const char* name, const uint32 maxStack)
		{
			auto* item = project.items.add(id);
			item->set_name(name);
			item->set_maxstack(maxStack);
			return item;
		}

		/// Puts items into the bags and returns the guid of the first stack they went to.
		uint64 Give(const uint32 itemId, const uint16 count) const
		{
			std::map<uint16, uint16> addedBySlot;
			REQUIRE(player->GetInventory().CreateItems(*project.items.getById(itemId), count, &addedBySlot) == inventory_change_failure::Okay);
			REQUIRE_FALSE(addedBySlot.empty());
			return player->GetInventory().GetItemAtSlot(addedBySlot.begin()->first)->GetGuid();
		}

		void FillBags() const
		{
			while (player->GetInventory().GetFreeSlotCount() > 0)
			{
				Give(FillerItem, 1);
			}
		}

		SpellCastResult Use(const uint64 itemGuid, const uint32 castTime = 0) const
		{
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Self);
			return player->CastSpell(targetMap, *combine, castTime, false, itemGuid);
		}

		uint16 Count(const uint32 itemId) const
		{
			return player->GetInventory().GetItemCount(itemId);
		}

		/// Lets a cast with a cast time run to its end.
		void FinishCast()
		{
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (player->IsCasting() && std::chrono::steady_clock::now() < deadline)
			{
				io.restart();
				io.run_for(std::chrono::milliseconds(5));
			}
			REQUIRE_FALSE(player->IsCasting());
		}
	};
}

TEST_CASE_METHOD(ItemCastFixture, "Using up the item a cast was started from still gives the result", "[item_cast]")
{
	const uint64 guid = Give(ScrapItem, ScrapsPerLeather);

	SECTION("instant")
	{
		CHECK(Use(guid) == spell_cast_result::CastOkay);
	}
	SECTION("with a cast time")
	{
		CHECK(Use(guid, CastTime) == spell_cast_result::CastOkay);
		CHECK(Count(ScrapItem) == ScrapsPerLeather);
		FinishCast();
	}

	CHECK(Count(ScrapItem) == 0);
	CHECK(Count(LeatherItem) == 1);
}

TEST_CASE_METHOD(ItemCastFixture, "Only the reagents are taken from a larger stack", "[item_cast]")
{
	const uint64 guid = Give(ScrapItem, 8);

	CHECK(Use(guid) == spell_cast_result::CastOkay);
	CHECK(Count(ScrapItem) == 5);
	CHECK(Count(LeatherItem) == 1);
}

TEST_CASE_METHOD(ItemCastFixture, "Too few items are not used up", "[item_cast]")
{
	const uint64 guid = Give(ScrapItem, ScrapsPerLeather - 1);

	CHECK(Use(guid) == spell_cast_result::FailedReagents);
	CHECK(Count(ScrapItem) == ScrapsPerLeather - 1);
	CHECK(Count(LeatherItem) == 0);
}

TEST_CASE_METHOD(ItemCastFixture, "Full bags keep an item cast from using up its reagents", "[item_cast]")
{
	const uint64 guid = Give(ScrapItem, 8);

	SECTION("full from the start")
	{
		FillBags();
		CHECK(Use(guid) == spell_cast_result::FailedInventoryFull);
	}
	SECTION("filled while casting")
	{
		CHECK(Use(guid, CastTime) == spell_cast_result::CastOkay);
		FillBags();
		FinishCast();
	}

	CHECK(Count(ScrapItem) == 8);
	CHECK(Count(LeatherItem) == 0);
}

TEST_CASE_METHOD(ItemCastFixture, "Selling the used item while casting costs nothing", "[item_cast]")
{
	const uint64 guid = Give(ScrapItem, 20);
	Give(ScrapItem, 5);
	Inventory& inventory = player->GetInventory();

	CHECK(Use(guid, CastTime) == spell_cast_result::CastOkay);
	uint16 slot = 0;
	REQUIRE(inventory.FindItemByGUID(guid, slot));
	REQUIRE(inventory.RemoveItem(slot, 0, true) == inventory_change_failure::Okay);
	const uint16 left = Count(ScrapItem);
	FinishCast();

	CHECK(Count(ScrapItem) == left);
	CHECK(Count(LeatherItem) == 0);
}

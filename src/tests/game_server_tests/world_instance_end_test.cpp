// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// When the time of a closing instance is up, its players are moved elsewhere within seconds. Nobody would
// see the end of a loot roll that is still open, so it is decided at once.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/loot_instance.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

using namespace mmo;

namespace
{
	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};
}

TEST_CASE("The end of an instance decides open loot rolls", "[world_instance]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	Universe universe{ io, timers };
	IdGenerator<uint64> objectIds{ 1 };
	NullTriggerHandler triggerHandler;
	ConditionMgr conditionMgr{ project.conditions };
	WorldInstanceManager manager{ io, universe, project, objectIds, triggerHandler, conditionMgr };

	// No map files exist for this directory.
	auto* map = project.maps.add(0);
	map->set_name("End Test");
	map->set_directory("Worlds/__end_test__/__end_test__");
	WorldInstance& world = manager.CreateInstance(0);
	CHECK_FALSE(world.HasEnded());

	auto* itemEntry = project.items.add(1);
	itemEntry->set_id(1);
	itemEntry->set_maxstack(20);
	itemEntry->set_quality(item_quality::Epic);

	proto::LootEntry lootEntry;
	auto* definition = lootEntry.add_groups()->add_definitions();
	definition->set_item(1);
	definition->set_dropchance(100.0f);
	definition->set_mincount(1);
	definition->set_maxcount(1);

	auto* unitEntry = project.units.add(1);
	unitEntry->set_name("Test Creature");
	unitEntry->set_minlevel(1);
	unitEntry->set_maxlevel(1);
	const auto creature = world.CreateCreature(*unitEntry, Vector3(0.0f, 0.0f, 0.0f), 0.0f, 0.0f);
	creature->ClearFieldChanges();
	world.AddGameObject(*creature);

	std::vector<std::weak_ptr<GamePlayerS>> recipients;
	auto loot = std::make_unique<LootInstance>(project.items, conditionMgr, creature->GetGuid(), &lootEntry, 0, 0, recipients, loot_method::GroupLoot, 0);
	loot->SetLootMethod(loot_method::GroupLoot, item_quality::Uncommon);
	loot->SetupGroupRollItems({ 1001, 1002 });
	creature->SetUnitLoot(std::move(loot));
	REQUIRE(creature->GetLoot()->HasActiveRolls());

	world.End();
	CHECK(world.HasEnded());
	CHECK_FALSE(creature->GetLoot()->HasActiveRolls());

	world.Resume();
	CHECK_FALSE(world.HasEnded());
}

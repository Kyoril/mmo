// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The hour a map's clock runs into raises OnHourOfDay from inside the instance's own update. Day and night
// routines answer it by activating spawners, and a world instance refuses new objects while it updates
// its objects: the world server aborted in debug builds whenever a real hour came round.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/objects/game_player_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/creature_spawner.h"
#include "game_server/world/regular_update.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 WatchmanEntry = 1;
	constexpr uint32 NightfallTrigger = 7;

	/// Activates the watchman's spawner, like the real handler does for SetSpawnState.
	struct NightfallHandler final : ITriggerHandler
	{
		uint32 executed = 0;

		void ExecuteTrigger(const proto::TriggerEntry& entry, TriggerContext context, uint32, bool) override
		{
			REQUIRE(entry.id() == NightfallTrigger);
			REQUIRE(context.world != nullptr);
			++executed;

			auto* spawner = context.world->FindCreatureSpawner("Watchman");
			REQUIRE(spawner != nullptr);
			spawner->SetState(true);
		}
	};

	struct NightfallFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		NightfallHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		std::shared_ptr<GamePlayerS> player;

		NightfallFixture()
		{
			auto* factionTemplate = project.factionTemplates.add(1);
			factionTemplate->set_name("Test");
			factionTemplate->set_flags(0);
			factionTemplate->set_faction(1);

			auto* watchman = project.units.add(WatchmanEntry);
			watchman->set_name("Watchman");
			watchman->set_minlevel(1);
			watchman->set_maxlevel(1);
			watchman->set_factiontemplate(1);
			watchman->set_malemodel(0);
			watchman->set_femalemodel(0);
			watchman->set_type(0);
			watchman->set_family(0);
			watchman->set_minlevelhealth(100);
			watchman->set_maxlevelhealth(100);

			auto* classEntry = project.classes.add(1);
			classEntry->set_powertype(proto::ClassEntry_PowerType_MANA);
			auto* levelValues = classEntry->add_levelbasevalues();
			levelValues->set_health(100);
			levelValues->set_mana(100);
			for (int i = 0; i < 5; ++i)
			{
				levelValues->add_attributes(10);
			}
			classEntry->add_xptonextlevel(100000);

			auto* raceEntry = project.races.add(1);
			raceEntry->set_name("Test Race");

			auto* trigger = project.triggers.add(NightfallTrigger);
			trigger->set_name("Nightfall");
			auto* event = trigger->add_newevents();
			event->set_type(trigger_event::OnHourOfDay);
			event->add_data(22);

			// No map files exist for this directory: no nav mesh, no collision.
			auto* map = project.maps.add(0);
			map->set_name("Hour Of Day Test");
			map->set_directory("Worlds/__hour_of_day_test__/__hour_of_day_test__");
			map->add_instance_triggers(NightfallTrigger);

			auto* spawn = map->add_unitspawns();
			spawn->set_name("Watchman");
			spawn->set_unitentry(WatchmanEntry);
			spawn->set_respawndelay(1000);
			spawn->set_positionx(0.0f);
			spawn->set_positiony(0.0f);
			spawn->set_positionz(0.0f);
			spawn->set_isactive(false);

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);

			player = std::make_shared<GamePlayerS>(project, timers);
			player->Initialize();
			player->Set<uint64>(object_fields::Guid, 0x4000, false);
			player->SetClass(*classEntry);
			player->SetRace(*raceEntry);
			player->SetLevel(1);
			player->Relocate(Vector3(5.0f, 0.0f, 0.0f), Radian(0.0f));
		}

		~NightfallFixture()
		{
			io.stop();
		}
	};
}

TEST_CASE_METHOD(NightfallFixture, "A spawner may be activated by the hour the clock runs into", "[hour_of_day][spawner][trigger]")
{
	WorldInstance& world = manager->CreateInstance(0);
	world.AddGameObject(*player);
	const auto* spawner = world.FindCreatureSpawner("Watchman");
	REQUIRE(spawner != nullptr);
	REQUIRE(spawner->GetCreatures().empty());

	// Nobody sets the clock to the full hour: a regular update carries it there.
	GameTime now = GetAsyncTimeMs();
	world.Update(RegularUpdate(now, 0.0f));
	world.GetGameTime().SetTime(22 * constants::OneHour - 500);
	world.Update(RegularUpdate(now, 0.0f));
	REQUIRE(triggerHandler.executed == 0);

	now += constants::OneSecond;
	world.Update(RegularUpdate(now, 1.0f));

	CHECK(triggerHandler.executed == 1);
	CHECK(spawner->GetCreatures().size() == 1);
	world.RemoveGameObject(*player);
}

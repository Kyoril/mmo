// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Class trainers greet players who walk up to them (trigger_event::OnPlayerApproach) and turn to
// them and back again. The greeting must come once per approach, never from a trainer who fights
// or is dead, and never leave a trainer looking the wrong way.

#include "catch.hpp"

#include "test_unit_factory.h"
#include "../nav_mesh_tests/synthetic_nav_map.h"

#include "game_server/ai/creature_ai.h"
#include "game_server/ai/player_approach_tracker.h"
#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/trigger_helper.h"
#include "asio/io_service.hpp"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	constexpr float SpawnFacing = 1.5f;
	constexpr uint32 GreetingTrigger = 7;

	struct RecordingTriggerHandler final : ITriggerHandler
	{
		std::vector<std::pair<uint32, uint64>> executed;

		void ExecuteTrigger(const proto::TriggerEntry& entry, TriggerContext context, uint32, bool) override
		{
			const auto unit = context.triggeringUnit.lock();
			executed.emplace_back(entry.id(), unit ? unit->GetGuid() : 0);
		}
	};

	struct ApproachFixture
	{
		test_nav::SyntheticNavMap navFiles{ { { 32, 32 } } };
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		RecordingTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		WorldInstance* world = nullptr;
		const Vector3 home = test_nav::PageCenter(32, 32);
		std::shared_ptr<GameCreatureS> trainer;
		std::shared_ptr<GamePlayerS> player;

		ApproachFixture()
		{
			auto* factionTemplate = project.factionTemplates.add(1);
			factionTemplate->set_name("Test");
			factionTemplate->set_flags(0);
			factionTemplate->set_faction(1);

			auto* trigger = project.triggers.add(GreetingTrigger);
			trigger->set_name("Greeting");
			auto* event = trigger->add_newevents();
			event->set_type(trigger_event::OnPlayerApproach);
			event->add_data(8);

			auto* entry = project.units.add(1);
			entry->set_name("Trainer");
			entry->set_minlevel(10);
			entry->set_maxlevel(10);
			entry->set_factiontemplate(1);
			entry->set_malemodel(0);
			entry->set_femalemodel(0);
			entry->set_type(0);
			entry->set_family(0);
			entry->set_minlevelhealth(100);
			entry->set_maxlevelhealth(100);
			entry->add_triggers(GreetingTrigger);

			auto* map = project.maps.add(0);
			map->set_name("Approach Test");
			map->set_directory(test_nav::SyntheticNavMap::Name);

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);

			trainer = world->CreateCreature(*entry, home, SpawnFacing, 0.0f);
			trainer->SetMovementType(creature_movement::None);
			world->AddGameObject(*trainer);

			// Skips the few seconds a fresh spawn waits before it starts to look around
			trainer->GetAI()->Idle();
			RunPosted();
		}

		~ApproachFixture()
		{
			io.stop();
		}

		void AddPlayer(const float distance)
		{
			player = test::MakeUnit(project, timers, 5);
			player->Set<uint64>(object_fields::Guid, 1000);
			player->Set<uint32>(object_fields::FactionTemplate, 1);
			player->Relocate(At(distance), Radian(0.0f));
			world->AddGameObject(*player);
			RunPosted();
		}

		[[nodiscard]] Vector3 At(const float distance) const
		{
			return home + Vector3(distance, 0.0f, 0.0f);
		}

		void Walk(const float distance)
		{
			player->Relocate(At(distance), Radian(0.0f));
			RunPosted();
		}

		void RunPosted()
		{
			for (int i = 0; i < 6; ++i)
			{
				io.restart();
				io.poll();
			}
		}
	};
}

TEST_CASE("The approach tracker reports a player once until they walk away", "[player_approach]")
{
	PlayerApproachTracker tracker(10);
	const auto sees = []() { return true; };

	CHECK_FALSE(tracker.Update(1, 12.0f, sees));
	CHECK(tracker.Update(1, 9.0f, sees));
	CHECK_FALSE(tracker.Update(1, 5.0f, sees));

	// Stepping back and forth over the edge is not a new approach
	CHECK_FALSE(tracker.Update(1, 11.0f, sees));
	CHECK_FALSE(tracker.Update(1, 9.0f, sees));

	CHECK_FALSE(tracker.Update(1, 14.0f, sees));
	CHECK(tracker.Update(1, 9.0f, sees));

	// Everybody counts on their own
	CHECK(tracker.Update(2, 9.0f, sees));
}

TEST_CASE("The approach tracker waits until the player can be noticed", "[player_approach]")
{
	PlayerApproachTracker tracker(10);
	CHECK_FALSE(tracker.Update(1, 9.0f, []() { return false; }));
	CHECK(tracker.Update(1, 8.0f, []() { return true; }));
}

TEST_CASE("The approach radius has a default and an upper limit", "[player_approach]")
{
	proto::TriggerEvent event;
	CHECK(GetPlayerApproachRadius(event) == PlayerApproachTracker::DefaultRadius);
	event.add_data(0);
	CHECK(GetPlayerApproachRadius(event) == PlayerApproachTracker::DefaultRadius);
	event.set_data(0, 15);
	CHECK(GetPlayerApproachRadius(event) == 15);
	event.set_data(0, 500);
	CHECK(GetPlayerApproachRadius(event) == PlayerApproachTracker::MaxRadius);
}

TEST_CASE_METHOD(ApproachFixture, "An idle creature notices a player walking up to it", "[player_approach]")
{
	AddPlayer(20.0f);
	Walk(10.0f);
	CHECK(triggerHandler.executed.empty());

	Walk(6.0f);
	REQUIRE(triggerHandler.executed.size() == 1);
	CHECK(triggerHandler.executed[0] == std::make_pair(GreetingTrigger, player->GetGuid()));

	Walk(3.0f);
	CHECK(triggerHandler.executed.size() == 1);

	Walk(20.0f);
	Walk(5.0f);
	CHECK(triggerHandler.executed.size() == 2);
}

TEST_CASE_METHOD(ApproachFixture, "A fighting or dead creature does not notice players", "[player_approach]")
{
	AddPlayer(20.0f);

	SECTION("Fighting")
	{
		trainer->SetInCombat(true, false);
	}
	SECTION("Dead")
	{
		trainer->Kill(nullptr);
		RunPosted();
		REQUIRE_FALSE(trainer->IsAlive());
	}

	Walk(5.0f);
	CHECK(triggerHandler.executed.empty());
}

TEST_CASE_METHOD(ApproachFixture, "A player who already stands there when a creature calms down does not approach", "[player_approach]")
{
	AddPlayer(20.0f);
	trainer->GetAI()->Reset();
	player->Relocate(At(5.0f), Radian(0.0f));
	triggerHandler.executed.clear();

	trainer->GetAI()->Idle();
	RunPosted();
	Walk(4.0f);
	CHECK(triggerHandler.executed.empty());
}

TEST_CASE_METHOD(ApproachFixture, "A creature turns to a player and back to its spawn facing", "[player_approach]")
{
	AddPlayer(5.0f);

	trainer->TurnTowards(*player);
	CHECK(trainer->GetFacing().GetValueRadians() == Approx(trainer->GetAngle(*player).GetValueRadians()));
	CHECK(trainer->GetFacing().GetValueRadians() != Approx(SpawnFacing));
	CHECK(trainer->GetPosition().IsNearlyEqual(home, 0.01f));

	trainer->TurnToHomeFacing();
	CHECK(trainer->GetFacing().GetValueRadians() == Approx(SpawnFacing));
}

TEST_CASE_METHOD(ApproachFixture, "A fighting creature does not turn for a greeting", "[player_approach]")
{
	AddPlayer(5.0f);
	trainer->SetInCombat(true, false);
	trainer->TurnTowards(*player);
	CHECK(trainer->GetFacing().GetValueRadians() == Approx(SpawnFacing));

	trainer->SetInCombat(false, false);
	trainer->TurnTowards(*player);
	const float facing = trainer->GetFacing().GetValueRadians();
	trainer->SetInCombat(true, false);
	trainer->TurnToHomeFacing();
	CHECK(trainer->GetFacing().GetValueRadians() == Approx(facing));
}

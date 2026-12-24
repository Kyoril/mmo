// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// AI states do not change the state from inside a signal handler, they post the change to the
// universe. Between posting and running, the creature can leave the world: the trigger action that
// despawns a creature on reset posts the removal in the very same tick. The posted change then ran
// on a freed creature and took the world server down in CreatureAICombatState::OnEnter
// (crash report 2026-12-24).

#include "catch.hpp"

#include "game_server/ai/creature_ai.h"
#include "game_server/ai/creature_ai_alert_state.h"
#include "game_server/ai/creature_ai_idle_state.h"
#include "game_server/ai/creature_ai_reset_state.h"
#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/trigger_handler.h"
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
	constexpr uint32 GuardTemplate = 1;
	constexpr uint32 IntruderTemplate = 2;

	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct PostedTransitionFixture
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

		proto::UnitEntry* guardEntry = nullptr;
		proto::UnitEntry* intruderEntry = nullptr;

		PostedTransitionFixture()
		{
			AddFactionTemplate(GuardTemplate, 1, 2);
			AddFactionTemplate(IntruderTemplate, 2, 1);

			guardEntry = AddUnitEntry(1, "Guard", GuardTemplate);
			intruderEntry = AddUnitEntry(2, "Intruder", IntruderTemplate);

			// No map files exist for this directory: no nav mesh (nobody finds a path home), LOS is unblocked.
			auto* map = project.maps.add(0);
			map->set_name("Posted Transition Test");
			map->set_directory("Worlds/__posted_transition_test__/__posted_transition_test__");

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);
		}

		~PostedTransitionFixture()
		{
			io.stop();
		}

		void AddFactionTemplate(const uint32 id, const uint32 faction, const uint32 enemyFaction)
		{
			auto* entry = project.factionTemplates.add(id);
			entry->set_name("Test");
			entry->set_flags(0);
			entry->set_faction(faction);
			entry->add_enemies(enemyFaction);
		}

		proto::UnitEntry* AddUnitEntry(const uint32 id, const char* name, const uint32 factionTemplate)
		{
			auto* entry = project.units.add(id);
			entry->set_name(name);
			entry->set_minlevel(3);
			entry->set_maxlevel(3);
			entry->set_factiontemplate(factionTemplate);
			entry->set_malemodel(0);
			entry->set_femalemodel(0);
			entry->set_type(0);
			entry->set_family(0);
			entry->set_minlevelhealth(100);
			entry->set_maxlevelhealth(100);
			return entry;
		}

		std::shared_ptr<GameCreatureS> Spawn(const proto::UnitEntry& entry, const Vector3& position)
		{
			auto creature = world->CreateCreature(entry, position, 0.0f, 0.0f);
			world->AddGameObject(*creature);
			return creature;
		}

		/// Queues the removal like the Despawn trigger action does.
		void PostDespawn(const std::shared_ptr<GameCreatureS>& creature)
		{
			std::weak_ptr<GameCreatureS> weak(creature);
			universe.Post([this, weak]()
				{
					if (const auto strong = weak.lock())
					{
						world->RemoveGameObject(*strong);
					}
				});
		}

		/// Runs everything that was posted to the io service.
		void RunPosted()
		{
			for (int i = 0; i < 6; ++i)
			{
				io.restart();
				io.poll();
			}
		}
	};

	template <typename TState>
	bool IsInState(const GameCreatureS& creature)
	{
		return dynamic_cast<TState*>(creature.GetAI()->GetCurrentState()) != nullptr;
	}
}

TEST_CASE_METHOD(PostedTransitionFixture, "A creature that despawns on reset does not become idle afterwards", "[creature_ai][posted_transition]")
{
	auto guard = Spawn(*guardEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto intruder = Spawn(*intruderEntry, Vector3(5.0f, 0.0f, 0.0f));
	RunPosted();

	PostDespawn(guard);
	guard->GetAI()->Reset();
	REQUIRE(IsInState<CreatureAIResetState>(*guard));

	SECTION("somebody still holds the creature")
	{
		RunPosted();
		CHECK(guard->GetWorldInstance() == nullptr);
		CHECK(guard->GetAI()->GetCurrentState() == nullptr);
	}

	SECTION("the creature is freed")
	{
		const std::weak_ptr<GameCreatureS> weakGuard(guard);
		guard.reset();
		RunPosted();
		CHECK(weakGuard.expired());
	}

	CHECK_FALSE(intruder->IsInCombat());
}

TEST_CASE_METHOD(PostedTransitionFixture, "An idle creature that despawns does not attack the enemy it just noticed", "[creature_ai][posted_transition]")
{
	auto guard = Spawn(*guardEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto intruder = Spawn(*intruderEntry, Vector3(5.0f, 0.0f, 0.0f));
	RunPosted();

	PostDespawn(guard);
	guard->GetAI()->Idle();

	SECTION("somebody still holds the creature")
	{
		RunPosted();
		CHECK(guard->GetAI()->GetCurrentState() == nullptr);
	}

	SECTION("the creature is freed")
	{
		const std::weak_ptr<GameCreatureS> weakGuard(guard);
		guard.reset();
		RunPosted();
		CHECK(weakGuard.expired());
	}

	CHECK_FALSE(intruder->IsInCombat());
}

TEST_CASE_METHOD(PostedTransitionFixture, "A creature does not attack an enemy that left the world in between", "[creature_ai][posted_transition]")
{
	auto guard = Spawn(*guardEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto intruder = Spawn(*intruderEntry, Vector3(5.0f, 0.0f, 0.0f));
	RunPosted();

	SECTION("noticed while idle")
	{
		PostDespawn(intruder);
		guard->GetAI()->Idle();
	}

	SECTION("attacked by it while alert")
	{
		guard->GetAI()->EnterAlert(*intruder);
		PostDespawn(intruder);
		guard->GetAI()->GetCurrentState()->OnDamage(*intruder);
	}

	RunPosted();
	CHECK_FALSE(guard->IsInCombat());
	CHECK(IsInState<CreatureAIIdleState>(*guard));
}

TEST_CASE_METHOD(PostedTransitionFixture, "A creature killed after noticing an enemy stays dead", "[creature_ai][posted_transition]")
{
	auto guard = Spawn(*guardEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto intruder = Spawn(*intruderEntry, Vector3(5.0f, 0.0f, 0.0f));
	RunPosted();

	guard->GetAI()->Idle();
	guard->Kill(nullptr);
	CreatureAIState* deathState = guard->GetAI()->GetCurrentState();
	RunPosted();

	CHECK(guard->GetAI()->GetCurrentState() == deathState);
	CHECK_FALSE(guard->IsInCombat());
}

TEST_CASE_METHOD(PostedTransitionFixture, "Two enemies noticed at once start one fight, not two", "[creature_ai][posted_transition]")
{
	auto guard = Spawn(*guardEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto first = Spawn(*intruderEntry, Vector3(5.0f, 0.0f, 0.0f));
	auto second = Spawn(*intruderEntry, Vector3(-5.0f, 0.0f, 0.0f));
	RunPosted();

	int fightsStarted = 0;
	CreatureAIState* state = nullptr;
	guard->GetAI()->Idle();
	for (int i = 0; i < 20; ++i)
	{
		io.restart();
		io.poll_one();
		if (guard->IsInCombat() && guard->GetAI()->GetCurrentState() != state)
		{
			state = guard->GetAI()->GetCurrentState();
			++fightsStarted;
		}
	}

	CHECK(fightsStarted == 1);
}

TEST_CASE_METHOD(PostedTransitionFixture, "Posted state changes of a creature that stays still happen", "[creature_ai][posted_transition]")
{
	auto guard = Spawn(*guardEntry, Vector3(0.0f, 0.0f, 0.0f));
	RunPosted();

	SECTION("reset ends in idle")
	{
		guard->GetAI()->Reset();
		RunPosted();
		CHECK(IsInState<CreatureAIIdleState>(*guard));
	}

	SECTION("a noticed enemy is attacked")
	{
		auto intruder = Spawn(*intruderEntry, Vector3(5.0f, 0.0f, 0.0f));
		guard->GetAI()->Idle();
		RunPosted();
		CHECK(guard->IsInCombat());
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// An idle creature that gets attacked calls nearby idle allies into the fight
// (CreatureAI::OnThreatened). Damage reaches the AI through takenDamage before threatened, so
// the idle state used to enter combat straight from OnDamage and never called for help. The
// only remaining assist path was the idle unit watcher, which fires on movement only: a
// stationary caster pulled from range fought alone while its camp mates stood next to it.
//
// A call for help reaches one wave of allies in line of sight: a called ally does not call
// again, or tightly packed camps would chain-pull.

#include "catch.hpp"

#include "game_server/ai/creature_ai.h"
#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/creature_spawner.h"
#include "game_server/world/summon_targeting.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "game/movement_info.h"
#include "shared/proto_data/project.h"
#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 BanditTemplate = 1;
	constexpr uint32 IntruderTemplate = 2;

	struct NullTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry&, TriggerContext, uint32, bool) override {}
	};

	struct AssistFixture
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

		proto::UnitEntry* banditEntry = nullptr;
		proto::UnitEntry* intruderEntry = nullptr;

		AssistFixture()
		{
			AddFactionTemplate(BanditTemplate, 1, 2);
			AddFactionTemplate(IntruderTemplate, 2, 1);

			banditEntry = AddUnitEntry(1, "Bandit", BanditTemplate);
			intruderEntry = AddUnitEntry(2, "Intruder", IntruderTemplate);

			// No map files exist for this directory: no nav mesh, no collision, LOS is unblocked.
			auto* map = project.maps.add(0);
			map->set_name("Assist Test");
			map->set_directory("Worlds/__assist_test__/__assist_test__");

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);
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

		/// Spawns a creature that never moves on its own (no idle movement, rooted in combat), so
		/// nothing in the test can wake the movement-driven unit watcher.
		std::shared_ptr<GameCreatureS> SpawnStationary(const proto::UnitEntry& entry, const Vector3& position)
		{
			auto creature = world->CreateCreature(entry, position, 0.0f, 0.0f);
			world->AddGameObject(*creature);

			// After the spawn: the unit finder only knows the creature once it was added. No unit
			// watcher exists yet, so this is not a movement anybody could observe.
			creature->ApplyMovementInfo({ movement_flags::Rooted, GetAsyncTimeMs(), position, Radian(0.0f), Radian(0), 0, Vector3::Zero });
			return creature;
		}

		/// Runs everything that was posted to the io service (assist calls are posted).
		void RunPosted()
		{
			for (int i = 0; i < 4; ++i)
			{
				io.restart();
				io.poll();
			}
		}

		~AssistFixture()
		{
			io.stop();
		}
	};
}

TEST_CASE_METHOD(AssistFixture, "Idle ally joins the fight when a stationary neighbour is attacked", "[creature_ai][assist]")
{
	// The pulled caster and its camp mate stand 4 m apart; the attacker is far outside both
	// creatures' aggro radius, like a player pulling with a ranged spell.
	auto caster = SpawnStationary(*banditEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto campMate = SpawnStationary(*banditEntry, Vector3(4.0f, 0.0f, 0.0f));
	auto intruder = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 35.0f));

	caster->GetAI()->Idle();
	campMate->GetAI()->Idle();
	RunPosted();

	REQUIRE_FALSE(caster->IsInCombat());
	REQUIRE_FALSE(campMate->IsInCombat());

	caster->Damage(10, 0, intruder.get(), damage_type::MagicalAbility);
	RunPosted();

	REQUIRE(caster->IsInCombat());
	CHECK(campMate->IsInCombat());

	// The camp mate fights the caster's attacker: a creature that puts a unit on its threat
	// list registers itself as one of that unit's attackers.
	bool campMateOnIntruder = false;
	intruder->ForEachAttacker([&](const GameUnitS& attacker)
	{
		campMateOnIntruder = campMateOnIntruder || &attacker == campMate.get();
	});
	CHECK(campMateOnIntruder);
}

TEST_CASE_METHOD(AssistFixture, "Idle ally outside the assist radius stays out of the fight", "[creature_ai][assist]")
{
	auto caster = SpawnStationary(*banditEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto farMate = SpawnStationary(*banditEntry, Vector3(15.0f, 0.0f, 0.0f));
	auto intruder = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 35.0f));

	caster->GetAI()->Idle();
	farMate->GetAI()->Idle();
	RunPosted();

	caster->Damage(10, 0, intruder.get(), damage_type::MagicalAbility);
	RunPosted();

	REQUIRE(caster->IsInCombat());
	CHECK_FALSE(farMate->IsInCombat());
}

TEST_CASE_METHOD(AssistFixture, "A called ally does not call for help again", "[creature_ai][assist]")
{
	// A chain of camp mates 6 m apart: the second one hears the attacked caster, the third only
	// hears the second. One call reaches one wave of allies, so the third stays out of the fight.
	auto caster = SpawnStationary(*banditEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto campMate = SpawnStationary(*banditEntry, Vector3(6.0f, 0.0f, 0.0f));
	auto secondWave = SpawnStationary(*banditEntry, Vector3(12.0f, 0.0f, 0.0f));
	auto intruder = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 35.0f));

	caster->GetAI()->Idle();
	campMate->GetAI()->Idle();
	secondWave->GetAI()->Idle();
	RunPosted();

	caster->Damage(10, 0, intruder.get(), damage_type::MagicalAbility);
	RunPosted();

	REQUIRE(caster->IsInCombat());
	REQUIRE(campMate->IsInCombat());
	CHECK_FALSE(secondWave->IsInCombat());
}

TEST_CASE_METHOD(AssistFixture, "Only units in the fight count as combat participants", "[creature_ai][participants]")
{
	// Random target selection of world bosses relies on this: a bystander on the same map must
	// never be struck by a mechanic of a fight it is not part of.
	auto boss = SpawnStationary(*banditEntry, Vector3(0.0f, 0.0f, 0.0f));
	auto attacker = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 35.0f));
	auto bystander = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 90.0f));

	boss->GetAI()->Idle();
	RunPosted();
	CHECK_FALSE(boss->IsCombatParticipant(attacker->GetGuid()));

	boss->Damage(10, 0, attacker.get(), damage_type::MagicalAbility);
	RunPosted();

	REQUIRE(boss->IsInCombat());
	CHECK(boss->IsCombatParticipant(attacker->GetGuid()));
	CHECK_FALSE(boss->IsCombatParticipant(bystander->GetGuid()));
}

TEST_CASE_METHOD(AssistFixture, "A summoned wave leaves players alone who are long gone", "[creature_ai][summon]")
{
	// The beacon on the watchtower calls three waves. Whoever lit it and left was attacked by the
	// later ones from across the map and stayed in combat until they despawned.
	const Vector3 tower(0.0f, 0.0f, 0.0f);
	auto defender = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 20.0f));
	auto traveller = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 300.0f));

	CHECK(CanSummonEngage(*world, tower, *defender));
	CHECK_FALSE(CanSummonEngage(*world, tower, *traveller));

	// In an instance the whole group belongs to the encounter, wherever it stands.
	project.maps.getById(0)->set_instancetype(proto::MapEntry_MapInstanceType_DUNGEON);
	CHECK(CanSummonEngage(*world, tower, *traveller));

	// Neither does a summon attack somebody on another map or the dead.
	auto& elsewhere = manager->CreateInstance(0);
	CHECK_FALSE(CanSummonEngage(elsewhere, tower, *defender));
	defender->Kill(nullptr);
	CHECK_FALSE(CanSummonEngage(*world, tower, *defender));
}

TEST_CASE_METHOD(AssistFixture, "An ambush attacks whoever sprang it as soon as it spawns", "[creature_ai][ambush]")
{
	// The waylayers on the Haven Road stood around for six seconds and then waited for the courier
	// to come into their aggro radius. The courier stands outside of it here and never moves.
	proto::UnitSpawnEntry& spawn = *project.maps.getById(0)->add_unitspawns();
	spawn.set_name("Waylayers");
	spawn.set_unitentry(banditEntry->id());
	spawn.set_maxcount(2);
	spawn.set_respawn(false);
	spawn.set_isactive(false);
	spawn.set_positionx(0.0f);
	spawn.set_positiony(0.0f);
	spawn.set_positionz(0.0f);

	// Spawners are created with the instance
	world = &manager->CreateInstance(0);

	auto courier = SpawnStationary(*intruderEntry, Vector3(0.0f, 0.0f, 35.0f));
	auto passerby = SpawnStationary(*banditEntry, Vector3(0.0f, 0.0f, 60.0f));

	auto* waylayers = world->FindCreatureSpawner("Waylayers");
	REQUIRE(waylayers != nullptr);
	CreatureSpawner& spawner = *waylayers;
	spawner.SetState(true);
	RunPosted();
	REQUIRE(spawner.GetCreatures().size() == 2);
	CHECK_FALSE(spawner.GetCreatures()[0]->IsInCombat());

	// Nobody attacks a unit of their own side, whatever the trigger asks for.
	EngageSpawnedCreatures(*world, spawner, *passerby);
	RunPosted();
	CHECK_FALSE(spawner.GetCreatures()[0]->IsInCombat());

	EngageSpawnedCreatures(*world, spawner, *courier);
	RunPosted();
	for (const auto& waylayer : spawner.GetCreatures())
	{
		CHECK(waylayer->IsInCombat());
		CHECK(waylayer->IsCombatParticipant(courier->GetGuid()));
	}
}

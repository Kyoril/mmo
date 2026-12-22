// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The trigger editor offers events that nothing raised: OnKill, OnDespawn, OnAttackSwing and
// OnSpellAuraRemoved. It also offers a Damage interrupt flag for spells that nothing evaluated.

#include "catch.hpp"

#include "game_server/condition_mgr.h"
#include "game_server/objects/game_creature_s.h"
#include "game/spell_target_map.h"
#include "game_server/trigger_handler.h"
#include "game_server/world/universe.h"
#include "game_server/world/world_instance.h"
#include "game_server/world/world_instance_manager.h"
#include "base/id_generator.h"
#include "base/timer_queue.h"
#include "game/aura.h"
#include "game/spell.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/trigger_helper.h"
#include "asio/io_service.hpp"

#include <functional>
#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 OwnerTemplate = 1;
	constexpr uint32 EnemyTemplate = 2;
	constexpr uint32 ShortRange = 1;
	constexpr uint32 BoltSpell = 1;
	constexpr uint32 BuffSpell = 2;
	constexpr uint32 TriggerId = 1;

	struct RecordingTriggerHandler final : ITriggerHandler
	{
		void ExecuteTrigger(const proto::TriggerEntry& entry, TriggerContext, uint32, bool) override
		{
			fired.push_back(entry.id());
			if (onFired)
			{
				onFired();
			}
		}

		std::vector<uint32> fired;
		std::function<void()> onFired;
	};

	struct TriggerEventFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		Universe universe{ io, timers };
		IdGenerator<uint64> objectIds{ 1 };
		RecordingTriggerHandler triggerHandler;
		std::unique_ptr<ConditionMgr> conditionMgr;
		std::unique_ptr<WorldInstanceManager> manager;
		WorldInstance* world = nullptr;

		proto::UnitEntry* ownerEntry = nullptr;
		proto::UnitEntry* enemyEntry = nullptr;
		proto::SpellEntry* bolt = nullptr;
		proto::SpellEntry* buff = nullptr;

		TriggerEventFixture()
		{
			AddFactionTemplate(OwnerTemplate, 1, 2);
			AddFactionTemplate(EnemyTemplate, 2, 1);

			ownerEntry = AddUnitEntry(1, "Owner", OwnerTemplate);
			enemyEntry = AddUnitEntry(2, "Enemy", EnemyTemplate);

			auto* range = project.ranges.add(ShortRange);
			range->set_range(10.0f);

			bolt = project.spells.add(BoltSpell);
			bolt->set_name("Bolt");
			bolt->set_rangetype(ShortRange);
			bolt->add_attributes(0);
			bolt->add_attributes(0);

			buff = project.spells.add(BuffSpell);
			buff->set_name("Buff");
			buff->set_rangetype(ShortRange);
			buff->add_attributes(0);
			buff->add_attributes(0);
			auto* effect = buff->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(aura_type::Dummy);
			effect->set_targeta(spell_effect_targets::Caster);

			// No map files exist for this directory: no nav mesh, no collision, LOS is unblocked.
			auto* map = project.maps.add(0);
			map->set_name("Trigger Event Test");
			map->set_directory("Worlds/__trigger_event_test__/__trigger_event_test__");

			conditionMgr = std::make_unique<ConditionMgr>(project.conditions);
			manager = std::make_unique<WorldInstanceManager>(io, universe, project, objectIds, triggerHandler, *conditionMgr);
			world = &manager->CreateInstance(0);
		}

		~TriggerEventFixture()
		{
			triggerHandler.onFired = nullptr;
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

		/// Gives the owner a trigger that reacts to the event.
		void AddTrigger(const trigger_event::Type event, const uint32 data = 0)
		{
			auto* trigger = project.triggers.add(TriggerId);
			trigger->set_id(TriggerId);
			auto* triggerEvent = trigger->add_newevents();
			triggerEvent->set_type(event);
			if (data != 0)
			{
				triggerEvent->add_data(data);
			}
			ownerEntry->add_triggers(TriggerId);
		}

		std::shared_ptr<GameCreatureS> Spawn(const proto::UnitEntry& entry, const Vector3& position)
		{
			auto creature = world->CreateCreature(entry, position, 0.0f, 0.0f);
			world->AddGameObject(*creature);
			return creature;
		}

		/// Starts the bolt with a long cast time and hits the caster.
		/// @return Whether the hit ended the cast.
		bool IsBoltInterruptedBy(const DamageType damageType)
		{
			const auto caster = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
			const auto target = Spawn(*enemyEntry, Vector3(5.0f, 0.0f, 0.0f));

			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			targetMap.SetUnitTarget(target->GetGuid());

			uint32 castsEnded = 0;
			const scoped_connection ended{ caster->finishedCasting.connect([&castsEnded](bool) { ++castsEnded; }) };
			REQUIRE(caster->CastSpell(targetMap, *bolt, 60000, false, 0, true) == spell_cast_result::CastOkay);
			REQUIRE(castsEnded == 0);

			REQUIRE(caster->Damage(1, spell_school::Normal, target.get(), damageType) == 1);
			return castsEnded != 0;
		}

		/// @param isProc A proc ignores the cooldown a previous cast left behind.
		void CastBuff(GameUnitS& caster, const bool isProc = false)
		{
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Self);
			REQUIRE(caster.CastSpell(targetMap, *buff, 0, isProc, 0, true) == spell_cast_result::CastOkay);
			REQUIRE(caster.HasAuraSpell(BuffSpell));
		}

		void RunPosted()
		{
			io.restart();
			io.poll();
		}
	};
}

TEST_CASE_METHOD(TriggerEventFixture, "A kill raises OnKill on the killer", "[trigger_event]")
{
	AddTrigger(trigger_event::OnKill);
	const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
	const auto victim = Spawn(*enemyEntry, Vector3(2.0f, 0.0f, 0.0f));

	victim->Damage(1, spell_school::Normal, owner.get(), damage_type::AttackSwing);
	CHECK(triggerHandler.fired.empty());

	victim->Damage(100000, spell_school::Normal, owner.get(), damage_type::AttackSwing);
	CHECK(triggerHandler.fired == std::vector<uint32>{ TriggerId });
}

TEST_CASE_METHOD(TriggerEventFixture, "Killing itself is not a kill", "[trigger_event]")
{
	AddTrigger(trigger_event::OnKill);
	const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));

	owner->Kill(owner.get());
	CHECK(triggerHandler.fired.empty());
}

TEST_CASE_METHOD(TriggerEventFixture, "Removing a creature raises OnDespawn while it is in the world", "[trigger_event]")
{
	AddTrigger(trigger_event::OnDespawn);
	const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));

	bool wasInWorld = false;
	triggerHandler.onFired = [&]() { wasInWorld = world->FindObjectByGuid(owner->GetGuid()) == owner.get(); };

	world->RemoveGameObject(*owner);
	CHECK(triggerHandler.fired == std::vector<uint32>{ TriggerId });
	CHECK(wasInWorld);
	CHECK(owner->GetWorldInstance() == nullptr);
}

TEST_CASE_METHOD(TriggerEventFixture, "An OnDespawn trigger may remove its owner itself", "[trigger_event]")
{
	AddTrigger(trigger_event::OnDespawn);
	const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
	const uint64 guid = owner->GetGuid();

	triggerHandler.onFired = [&]() { world->RemoveGameObject(*owner); };

	world->RemoveGameObject(*owner);
	CHECK(triggerHandler.fired.size() == 1);
	CHECK(world->FindObjectByGuid(guid) == nullptr);
}

TEST_CASE_METHOD(TriggerEventFixture, "A connecting auto attack raises OnAttackSwing", "[trigger_event]")
{
	AddTrigger(trigger_event::OnAttackSwing);
	const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
	const auto victim = Spawn(*enemyEntry, Vector3(1.0f, 0.0f, 0.0f));

	owner->StartAttack(victim);
	triggerHandler.fired.clear();

	SECTION("in range")
	{
		owner->OnAttackSwing();
		CHECK(triggerHandler.fired == std::vector<uint32>{ TriggerId });
	}

	SECTION("out of range")
	{
		victim->Relocate(Vector3(50.0f, 0.0f, 0.0f), Radian(0.0f));
		owner->OnAttackSwing();
		CHECK(triggerHandler.fired.empty());
	}
}

TEST_CASE_METHOD(TriggerEventFixture, "A removed aura raises OnSpellAuraRemoved for its spell", "[trigger_event]")
{
	SECTION("the filtered spell")
	{
		AddTrigger(trigger_event::OnSpellAuraRemoved, BuffSpell);
		const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
		CastBuff(*owner);
		RunPosted();
		CHECK(triggerHandler.fired.empty());

		owner->RemoveAllAurasFromCaster(owner->GetGuid(), BuffSpell);
		RunPosted();
		CHECK(triggerHandler.fired == std::vector<uint32>{ TriggerId });
	}

	SECTION("another spell")
	{
		AddTrigger(trigger_event::OnSpellAuraRemoved, BoltSpell);
		const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
		CastBuff(*owner);
		owner->RemoveAllAurasFromCaster(owner->GetGuid(), BuffSpell);
		RunPosted();
		CHECK(triggerHandler.fired.empty());
	}

	SECTION("refreshed before the next tick")
	{
		AddTrigger(trigger_event::OnSpellAuraRemoved, BuffSpell);
		const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
		CastBuff(*owner);
		owner->RemoveAllAurasFromCaster(owner->GetGuid(), BuffSpell);
		CastBuff(*owner, true);
		RunPosted();
		CHECK(triggerHandler.fired.empty());
	}

	SECTION("the owner leaves the world")
	{
		AddTrigger(trigger_event::OnSpellAuraRemoved, BuffSpell);
		const auto owner = Spawn(*ownerEntry, Vector3(0.0f, 0.0f, 0.0f));
		CastBuff(*owner);
		world->RemoveGameObject(*owner);
		RunPosted();
		CHECK(triggerHandler.fired.empty());
	}
}

TEST_CASE_METHOD(TriggerEventFixture, "Damage interrupts only casts that opted in", "[spell][interrupt]")
{
	SECTION("direct damage, flag set")
	{
		bolt->set_interruptflags(spell_interrupt_flags::Damage);
		CHECK(IsBoltInterruptedBy(damage_type::AttackSwing));
	}

	SECTION("periodic damage, flag set")
	{
		bolt->set_interruptflags(spell_interrupt_flags::Damage);
		CHECK_FALSE(IsBoltInterruptedBy(damage_type::Periodic));
	}

	SECTION("direct damage, flag not set")
	{
		bolt->set_interruptflags(spell_interrupt_flags::Movement);
		CHECK_FALSE(IsBoltInterruptedBy(damage_type::AttackSwing));
	}
}

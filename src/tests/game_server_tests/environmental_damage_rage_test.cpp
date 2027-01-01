// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Rage from damage taken: a hit by an enemy gives rage, damage from the surroundings (fall, drowning,
// lava, fire) does not, in combat or out of it.

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include "game/aura.h"
#include "game_server/spells/aura_container.h"

using namespace mmo;
using namespace mmo::pet_tests;

namespace
{
	constexpr uint32 BurningSpellId = 970;
	constexpr uint32 DamageOverTimeSpellId = 971;
	constexpr uint32 ShortBreathSpellId = 972;

	constexpr uint32 MaxHealth = 10000;
	constexpr uint32 DamageTaken = 500;
	constexpr int32 RageBefore = 20;

	/// 500 damage at level 4: 500 / (0.0091107836 x 16 + 3.225598133 x 4 + 4.2652911) x 2.5, rounded down
	constexpr int32 RageFromHit = 72;

	struct EnvironmentalRageFixture : PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> victim;
		std::shared_ptr<GamePlayerS> enemy;

		EnvironmentalRageFixture()
		{
			// The breath lasts 0.1 seconds with the aura of the drowning case.
			project.combatSettings.set_breath_duration_seconds(1.0f);
			project.combatSettings.set_drowning_interval_ms(100);
			project.combatSettings.set_drowning_damage_percent(5.0f);

			// Rage must only change by damage here, however long a case takes.
			project.combatSettings.set_rage_decay_per_second(0.0f);

			victim = SpawnPlayer(4);
			enemy = SpawnPlayer(4);
			enemy->Set<uint32>(object_fields::FactionTemplate, MonsterTemplate);

			victim->Set<uint32>(object_fields::PowerType, power_type::Rage);
			victim->Set<uint32>(object_fields::MaxRage, 1000);
			victim->Set<int32>(object_fields::Rage, RageBefore);
			victim->Set<uint32>(object_fields::MaxHealth, MaxHealth);
			victim->Set<uint32>(object_fields::Health, MaxHealth);

			// A periodic tick rolls for a critical hit, which would change the damage and with it the rage.
			victim->ModifyCritChanceTakenBonus(100.0f, false);
		}

		~EnvironmentalRageFixture()
		{
			RunQueuedWork();
		}

		proto::SpellEntry& AddEffectSpell(const uint32 id, const spell_effects::Type type, const int32 basePoints)
		{
			AddSpell(id, "Test Spell");
			proto::SpellEntry& spell = *project.spells.getById(id);
			spell.set_rank(1);
			spell.set_baseid(id);
			auto* effect = spell.mutable_effects(0);
			effect->set_type(type);
			effect->set_basepoints(basePoints);
			effect->set_targeta(spell_effect_targets::TargetAny);
			return spell;
		}

		/// A fire like the one of a campfire (spell 1450): 5 % of the maximum health.
		void Burn(GamePlayerS& caster)
		{
			auto* effect = AddEffectSpell(BurningSpellId, spell_effects::EnvironmentalDamage, 5).mutable_effects(0);
			effect->set_miscvaluea(environmental_damage_type::Fire);
			REQUIRE(CastAt(caster, BurningSpellId, victim.get()) == spell_cast_result::CastOkay);
		}

		void ApplyAura(const uint32 id, const aura_type::Type type, const int32 basePoints, const uint64 casterGuid, const GameTime duration, const uint32 amplitude)
		{
			proto::SpellEntry& spell = AddEffectSpell(id, spell_effects::ApplyAura, basePoints);
			spell.mutable_effects(0)->set_aura(static_cast<uint32>(type));
			spell.mutable_effects(0)->set_amplitude(amplitude);

			auto container = std::make_shared<AuraContainer>(*victim, casterGuid, spell, duration, /*itemGuid=*/0);
			container->AddAuraEffect(spell.effects(0), basePoints);
			victim->ApplyAura(std::move(container));
		}

		/// Waits for the one hit of 500 damage.
		void WaitForHit()
		{
			REQUIRE(RunUntil([this] { return victim->GetHealth() < MaxHealth; }));
			REQUIRE(victim->GetHealth() == MaxHealth - DamageTaken);
		}

		int32 Rage() const
		{
			return victim->Get<int32>(object_fields::Rage);
		}
	};
}

TEST_CASE_METHOD(EnvironmentalRageFixture, "Fire without an attacker gives no rage", "[environmental_rage]")
{
	const bool inCombat = GENERATE(false, true);
	victim->SetInCombat(inCombat, inCombat);
	REQUIRE(victim->IsInCombat() == inCombat);

	// A hazard lets the player in it cast the spell on itself.
	Burn(*victim);
	WaitForHit();
	CHECK(Rage() == RageBefore);
}

TEST_CASE_METHOD(EnvironmentalRageFixture, "Drowning gives no rage", "[environmental_rage]")
{
	ApplyAura(ShortBreathSpellId, aura_type::ModMaxBreathPct, -90, victim->GetGuid(), 0, 0);
	victim->ApplyWaterDepth(5.0f);
	REQUIRE(RunUntil([this] { return victim->GetHealth() < MaxHealth; }));
	CHECK(victim->IsAlive());
	CHECK(Rage() == RageBefore);
}

TEST_CASE_METHOD(EnvironmentalRageFixture, "The same damage dealt by an enemy gives rage", "[environmental_rage]")
{
	SECTION("Fire")
	{
		Burn(*enemy);
	}

	SECTION("A hit")
	{
		REQUIRE(victim->Damage(DamageTaken, spell_school::Normal, enemy.get(), damage_type::PhysicalAbility) == DamageTaken);
	}

	WaitForHit();
	CHECK(Rage() == RageBefore + RageFromHit);
}

TEST_CASE_METHOD(EnvironmentalRageFixture, "Periodic damage gives rage even when its caster is gone", "[environmental_rage]")
{
	uint64 casterGuid = enemy->GetGuid();
	SECTION("Caster present")
	{
	}

	SECTION("Caster gone")
	{
		// Nobody in the world has this guid.
		casterGuid = 0x7FFF;
		REQUIRE(world->FindObjectByGuid(casterGuid) == nullptr);
	}

	ApplyAura(DamageOverTimeSpellId, aura_type::PeriodicDamage, DamageTaken, casterGuid, 20, 20);
	WaitForHit();
	CHECK(Rage() == RageBefore + RageFromHit);
}

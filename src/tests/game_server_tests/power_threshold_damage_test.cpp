// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// ModDamageDonePctAbovePower raises the owner's outgoing melee damage by its basepoints while the
// owner's power of type miscvaluea is at or above miscvalueb. It is evaluated when damage is dealt:
// GameUnitS::GetPowerThresholdDamageMultiplier() is the single factor every melee damage path
// (auto-attacks and weapon techniques) multiplies in.

#include "catch.hpp"
#include "test_unit_factory.h"

#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "game/aura.h"
#include "game/spell.h"
#include "base/clock.h"
#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 FirstSpellId = 1600;
	constexpr uint32 SecondSpellId = 1601;
	constexpr uint64 CasterGuid = 79;
	constexpr GameTime BuffDuration = 30000;
	constexpr int32 Threshold = 50;

	struct PowerThresholdFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		std::shared_ptr<GamePlayerS> attacker;

		PowerThresholdFixture()
		{
			attacker = test::MakeUnit(project, timers);
			attacker->Set<uint32>(object_fields::MaxRage, 100);
			AddSpell(FirstSpellId, 10);
			AddSpell(SecondSpellId, 5);
		}

		void AddSpell(const uint32 id, const int32 basePoints)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Power Threshold Damage");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_rank(1);
			spell->set_baseid(id);
			spell->set_duration(static_cast<int32>(BuffDuration));

			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(static_cast<uint32>(aura_type::ModDamageDonePctAbovePower));
			effect->set_basepoints(basePoints);
			effect->set_miscvaluea(power_type::Rage);
			effect->set_miscvalueb(Threshold);
			effect->set_targeta(spell_effect_targets::Caster);
		}

		void Apply(const uint32 spellId)
		{
			const auto* spell = project.spells.getById(spellId);
			REQUIRE(spell);
			auto container = std::make_shared<AuraContainer>(*attacker, CasterGuid, *spell, BuffDuration, 0);
			container->AddAuraEffect(spell->effects(0), spell->effects(0).basepoints());
			attacker->ApplyAura(std::move(container));
		}

		void SetRage(const int32 rage)
		{
			attacker->Set<int32>(object_fields::Rage, rage);
		}
	};
}

TEST_CASE_METHOD(PowerThresholdFixture, "Damage is unmodified below the power threshold and raised at or above it", "[power_threshold]")
{
	Apply(FirstSpellId);

	SetRage(49);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.0f));

	SetRage(50);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.10f));

	SetRage(80);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.10f));
}

TEST_CASE_METHOD(PowerThresholdFixture, "The bonus follows the power as it crosses the threshold", "[power_threshold]")
{
	Apply(FirstSpellId);

	SetRage(80);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.10f));
	SetRage(10);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.0f));
}

TEST_CASE_METHOD(PowerThresholdFixture, "Removing the aura removes the bonus", "[power_threshold]")
{
	SetRage(80);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.0f));

	Apply(FirstSpellId);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.10f));

	REQUIRE(attacker->RemoveAuraBySpellId(FirstSpellId));
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.0f));
}

TEST_CASE_METHOD(PowerThresholdFixture, "Two auras add", "[power_threshold]")
{
	SetRage(80);
	Apply(FirstSpellId);
	Apply(SecondSpellId);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.15f));

	SetRage(20);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.0f));
}

TEST_CASE_METHOD(PowerThresholdFixture, "An aura for another power type ignores rage", "[power_threshold]")
{
	auto* spell = project.spells.getById(FirstSpellId);
	REQUIRE(spell);
	spell->mutable_effects(0)->set_miscvaluea(power_type::Energy);

	Apply(FirstSpellId);
	attacker->Set<int32>(object_fields::Energy, 10);
	SetRage(80);
	CHECK(attacker->GetPowerThresholdDamageMultiplier() == Approx(1.0f));
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// ModMeleeCritChance adds its basepoints as percentage points to the owner's crit chance with
// auto-attacks (GameUnitS::CriticalHitChance) and exposes the sum to the melee technique crit
// roll through GetMeleeCritChanceBonus().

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
	constexpr uint32 FirstCritSpellId = 1500;
	constexpr uint32 SecondCritSpellId = 1501;
	constexpr uint64 CasterGuid = 78;
	constexpr GameTime BuffDuration = 30000;

	struct MeleeCritFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		std::shared_ptr<GamePlayerS> attacker;
		std::shared_ptr<GamePlayerS> victim;

		MeleeCritFixture()
		{
			attacker = test::MakeUnit(project, timers);
			victim = test::MakeUnit(project, timers);
			AddCritBuff(FirstCritSpellId, 5);
			AddCritBuff(SecondCritSpellId, 3);
		}

		void AddCritBuff(const uint32 id, const int32 basePoints)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Melee Crit");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_rank(1);
			spell->set_baseid(id);
			spell->set_duration(static_cast<int32>(BuffDuration));

			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(static_cast<uint32>(aura_type::ModMeleeCritChance));
			effect->set_basepoints(basePoints);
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

		float AutoAttackCrit() const
		{
			return attacker->CriticalHitChance(*victim, weapon_attack::BaseAttack);
		}
	};
}

TEST_CASE_METHOD(MeleeCritFixture, "ModMeleeCritChance raises auto-attack crit by its basepoints and restores it on removal", "[melee_crit]")
{
	const float base = AutoAttackCrit();
	REQUIRE(base < 90.0f);

	Apply(FirstCritSpellId);
	CHECK(AutoAttackCrit() == Approx(base + 5.0f));

	REQUIRE(attacker->RemoveAuraBySpellId(FirstCritSpellId));
	CHECK(AutoAttackCrit() == Approx(base));
}

TEST_CASE_METHOD(MeleeCritFixture, "ModMeleeCritChance auras add up", "[melee_crit]")
{
	const float base = AutoAttackCrit();

	Apply(FirstCritSpellId);
	Apply(SecondCritSpellId);
	CHECK(AutoAttackCrit() == Approx(base + 8.0f));

	REQUIRE(attacker->RemoveAuraBySpellId(FirstCritSpellId));
	CHECK(AutoAttackCrit() == Approx(base + 3.0f));
}

TEST_CASE_METHOD(MeleeCritFixture, "The melee technique crit roll reads the aura bonus", "[melee_crit]")
{
	// HandleWeaponPercentDamage adds GetMeleeCritChanceBonus() to its crit chance.
	CHECK(attacker->GetMeleeCritChanceBonus() == Approx(0.0f));

	Apply(FirstCritSpellId);
	Apply(SecondCritSpellId);
	CHECK(attacker->GetMeleeCritChanceBonus() == Approx(8.0f));

	REQUIRE(attacker->RemoveAuraBySpellId(SecondCritSpellId));
	CHECK(attacker->GetMeleeCritChanceBonus() == Approx(5.0f));

	REQUIRE(attacker->RemoveAuraBySpellId(FirstCritSpellId));
	CHECK(attacker->GetMeleeCritChanceBonus() == Approx(0.0f));
}

TEST_CASE_METHOD(MeleeCritFixture, "The replicated melee crit field includes the ModMeleeCritChance bonus", "[melee_crit]")
{
	attacker->UpdateCombatStatFields();
	const float base = attacker->Get<float>(object_fields::MeleeCritChance);

	Apply(FirstCritSpellId);
	CHECK(attacker->Get<float>(object_fields::MeleeCritChance) == Approx(base + 5.0f));

	REQUIRE(attacker->RemoveAuraBySpellId(FirstCritSpellId));
	CHECK(attacker->Get<float>(object_fields::MeleeCritChance) == Approx(base));
}

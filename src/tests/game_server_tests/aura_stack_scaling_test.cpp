// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Auras flagged spell_attributes_b::ScaleWithStacks apply every effect at basepoints x stack
// count: a 5% attack speed buff at three stacks hastes by 15%. Each stack change re-applies the
// cached modifiers with the new magnitude, a re-application at max stacks only refreshes the
// duration, and removing the aura restores the unbuffed value. Auras without the bit keep one
// stack's magnitude however many stacks they carry.

#include "catch.hpp"
#include "test_unit_factory.h"

#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "game/aura.h"
#include "game/spell.h"
#include "base/clock.h"
#include "asio/io_service.hpp"

#include <cmath>
#include <cstdlib>
#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 MomentumSpellId = 1400;
	constexpr uint32 PlainStackSpellId = 1401;
	constexpr uint32 DamageModSpellId = 1402;
	constexpr uint32 AffectedSpellId = 1403;

	constexpr uint64 CasterGuid = 77;
	constexpr uint64 AffectedFamily = 0x20;
	constexpr GameTime BuffDuration = 30000;

	struct AuraStackFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		std::shared_ptr<GamePlayerS> unit;

		AuraStackFixture()
		{
			unit = test::MakeUnit(project, timers);

			AddStackingBuff(MomentumSpellId, aura_type::ModAttackSpeed, 5, true);
			AddStackingBuff(PlainStackSpellId, aura_type::ModAttackSpeed, 5, false);

			auto* damageMod = AddStackingBuff(DamageModSpellId, aura_type::AddPctModifier, 10, true);
			damageMod->mutable_effects(0)->set_miscvaluea(spell_mod_op::Damage);
			damageMod->mutable_effects(0)->set_affectmask(AffectedFamily);

			auto* affected = project.spells.add(AffectedSpellId);
			affected->add_attributes(0);
			affected->add_attributes(0);
			affected->set_familyflags(AffectedFamily);
		}

		proto::SpellEntry* AddStackingBuff(const uint32 id, const aura_type::Type aura, const int32 basePoints, const bool scaleWithStacks)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Stacking Buff");
			spell->add_attributes(0);
			spell->add_attributes(scaleWithStacks ? spell_attributes_b::ScaleWithStacks : 0);
			spell->set_rank(1);
			spell->set_baseid(id);
			spell->set_duration(static_cast<int32>(BuffDuration));
			spell->set_stackamount(5);
			spell->set_stack_reset_policy(1);

			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(static_cast<uint32>(aura));
			effect->set_basepoints(basePoints);
			effect->set_targeta(spell_effect_targets::Caster);
			return spell;
		}

		std::shared_ptr<AuraContainer> MakeAura(const uint32 spellId) const
		{
			const auto* spell = project.spells.getById(spellId);
			REQUIRE(spell);
			auto container = std::make_shared<AuraContainer>(*unit, CasterGuid, *spell, BuffDuration, 0);
			container->AddAuraEffect(spell->effects(0), spell->effects(0).basepoints());
			return container;
		}

		void Apply(const uint32 spellId, const uint32 times = 1)
		{
			for (uint32 i = 0; i < times; ++i)
			{
				unit->ApplyAura(MakeAura(spellId));
			}
		}

		const AuraContainer* Find(const uint32 spellId) const
		{
			const AuraContainer* found = nullptr;
			unit->ForEachAura([&](const AuraContainer& aura)
				{
					if (aura.GetSpellId() == spellId)
					{
						found = &aura;
					}
				});
			return found;
		}

		uint32 AttackTime() const
		{
			return unit->GetAutoAttackTime(weapon_attack::BaseAttack);
		}
	};

	uint32 Hasted(const uint32 base, const double pct)
	{
		return static_cast<uint32>(std::lround(static_cast<double>(base) / (1.0 + pct / 100.0)));
	}

	bool WithinOne(const uint32 actual, const uint32 expected)
	{
		return std::abs(static_cast<int64>(actual) - static_cast<int64>(expected)) <= 1;
	}
}

TEST_CASE_METHOD(AuraStackFixture, "ScaleWithStacks multiplies ModAttackSpeed by the stack count", "[aura_stacks]")
{
	const uint32 base = AttackTime();
	REQUIRE(base > 0);

	Apply(MomentumSpellId, 3);
	REQUIRE(Find(MomentumSpellId));
	CHECK(Find(MomentumSpellId)->GetStackCount() == 3);
	CHECK(WithinOne(AttackTime(), Hasted(base, 15.0)));

	Apply(MomentumSpellId, 3);
	CHECK(Find(MomentumSpellId)->GetStackCount() == 5);
	CHECK(WithinOne(AttackTime(), Hasted(base, 25.0)));
}

TEST_CASE_METHOD(AuraStackFixture, "At max stacks a re-application refreshes the duration", "[aura_stacks]")
{
	const uint32 base = AttackTime();

	// The aura at five stacks with 10 of its 30 seconds left, i.e. 20 seconds after it was last
	// refreshed. Built like a restored aura, since the test cannot wait out real time.
	auto aged = MakeAura(MomentumSpellId);
	aged->SetInitialRemainingTime(BuffDuration - 20000);
	aged->SetStackCount(5);
	unit->ApplyAura(std::move(aged));
	REQUIRE(Find(MomentumSpellId));
	REQUIRE(Find(MomentumSpellId)->GetRemainingTime() <= 10000);
	CHECK(WithinOne(AttackTime(), Hasted(base, 25.0)));

	Apply(MomentumSpellId);

	const AuraContainer* aura = Find(MomentumSpellId);
	REQUIRE(aura);
	CHECK(aura->GetStackCount() == 5);
	CHECK(aura->GetRemainingTime() > BuffDuration - 1000);
	CHECK(aura->GetRemainingTime() <= BuffDuration);
	CHECK(WithinOne(AttackTime(), Hasted(base, 25.0)));
}

TEST_CASE_METHOD(AuraStackFixture, "Without ScaleWithStacks the magnitude stays one stack", "[aura_stacks]")
{
	const uint32 base = AttackTime();

	Apply(PlainStackSpellId, 3);
	REQUIRE(Find(PlainStackSpellId));
	CHECK(Find(PlainStackSpellId)->GetStackCount() == 3);
	CHECK(WithinOne(AttackTime(), Hasted(base, 5.0)));
}

TEST_CASE_METHOD(AuraStackFixture, "Removing a scaled aura restores the base value", "[aura_stacks]")
{
	const uint32 base = AttackTime();

	Apply(MomentumSpellId, 5);
	REQUIRE(Find(MomentumSpellId)->GetStackCount() == 5);
	REQUIRE(AttackTime() != base);

	REQUIRE(unit->RemoveAuraBySpellId(MomentumSpellId));
	CHECK(AttackTime() == base);
	CHECK(unit->GetAttackSpeedMultiplier() == Approx(1.0f));
}

TEST_CASE_METHOD(AuraStackFixture, "ScaleWithStacks scales an AddPctModifier", "[aura_stacks]")
{
	Apply(DamageModSpellId, 4);
	REQUIRE(Find(DamageModSpellId));
	CHECK(Find(DamageModSpellId)->GetStackCount() == 4);
	CHECK(unit->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, AffectedSpellId) == 40);

	REQUIRE(unit->RemoveAuraBySpellId(DamageModSpellId));
	CHECK(unit->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, AffectedSpellId) == 0);
}

TEST_CASE_METHOD(AuraStackFixture, "A suspended scaled aura resumes at the current stack count", "[aura_stacks]")
{
	const uint32 base = AttackTime();

	Apply(MomentumSpellId, 3);
	auto* aura = const_cast<AuraContainer*>(Find(MomentumSpellId));
	REQUIRE(aura);
	CHECK(WithinOne(AttackTime(), Hasted(base, 15.0)));

	// A weapon requirement suspends the aura without removing it.
	aura->SetApplied(false);
	CHECK(AttackTime() == base);

	aura->SetApplied(true);
	CHECK(WithinOne(AttackTime(), Hasted(base, 15.0)));

	// A stack gained while suspended takes effect on resume, not before.
	aura->SetApplied(false);
	Apply(MomentumSpellId);
	REQUIRE(aura->GetStackCount() == 4);
	CHECK(AttackTime() == base);

	aura->SetApplied(true);
	CHECK(WithinOne(AttackTime(), Hasted(base, 20.0)));
}

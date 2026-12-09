// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// DamageImmunity: miscvaluea is a mask of damage schools (bit = school). Without a mask the aura
// grants immunity to its spell's own school, as it always did.

#include "catch.hpp"
#include "test_unit_factory.h"

#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "game/aura.h"
#include "game/spell.h"
#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 ImmunitySpellId = 1510;
	constexpr uint64 CasterGuid = 79;
	constexpr GameTime ImmunityDuration = 4000;

	struct DamageImmunityFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		std::shared_ptr<GamePlayerS> unit;

		DamageImmunityFixture()
		{
			unit = test::MakeUnit(project, timers);
		}

		void Apply(const uint32 spellSchool, const int32 schoolMask)
		{
			auto* spell = project.spells.add(ImmunitySpellId);
			spell->set_name("Immunity");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_spellschool(spellSchool);
			spell->set_duration(static_cast<int32>(ImmunityDuration));

			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(static_cast<uint32>(aura_type::DamageImmunity));
			effect->set_miscvaluea(schoolMask);
			effect->set_targeta(spell_effect_targets::Caster);

			auto container = std::make_shared<AuraContainer>(*unit, CasterGuid, *spell, ImmunityDuration, 0);
			container->AddAuraEffect(spell->effects(0), 0);
			unit->ApplyAura(std::move(container));
		}
	};
}

TEST_CASE_METHOD(DamageImmunityFixture, "DamageImmunity without a mask covers the spell's school", "[damage_immunity]")
{
	Apply(spell_school::Fire, 0);

	CHECK(unit->IsImmuneToSchool(spell_school::Fire));
	CHECK_FALSE(unit->IsImmuneToSchool(spell_school::Normal));
	CHECK_FALSE(unit->IsImmuneToSchool(spell_school::Frost));

	unit->RemoveAuraBySpellId(ImmunitySpellId);
	CHECK_FALSE(unit->IsImmuneToSchool(spell_school::Fire));
}

TEST_CASE_METHOD(DamageImmunityFixture, "DamageImmunity with a mask covers exactly the masked schools", "[damage_immunity]")
{
	// Every school but physical, on a physical spell.
	Apply(spell_school::Normal, 0x7E);

	CHECK_FALSE(unit->IsImmuneToSchool(spell_school::Normal));
	for (const uint32 school : { spell_school::Holy, spell_school::Fire, spell_school::Nature, spell_school::Frost, spell_school::Shadow, spell_school::Arcane })
	{
		INFO("school " << school);
		CHECK(unit->IsImmuneToSchool(school));
	}

	unit->RemoveAuraBySpellId(ImmunitySpellId);
	for (uint32 school = 0; school < spell_school::End; ++school)
	{
		INFO("school " << school);
		CHECK_FALSE(unit->IsImmuneToSchool(school));
	}
}

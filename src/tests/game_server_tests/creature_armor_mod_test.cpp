// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A creature's armor field is its template (or stat formula) armor with the armor unit modifiers
// applied, exactly like a player's. Percentage resistance auras (the Warrior's armor-shattering
// debuff) multiply per aura, and the field returns to the unmodified value when they fade.

#include "catch.hpp"

#include "game_server/objects/game_creature_s.h"
#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "game/aura.h"
#include "game/spell.h"
#include "base/timer_queue.h"
#include "shared/proto_data/project.h"
#include "shared/proto_data/units.pb.h"
#include "shared/proto_data/unit_classes.pb.h"
#include "shared/proto_data/spells.pb.h"
#include "asio/io_service.hpp"

#include <memory>

using namespace mmo;

namespace
{
	constexpr uint32 ShatterSpellId = 1500;
	constexpr uint32 TemplateArmor = 1000;
	constexpr uint32 FormulaBaseArmor = 400;
	constexpr uint32 CreatureLevel = 2;
	constexpr GameTime AuraDuration = 30000;

	struct CreatureArmorFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		proto::UnitEntry* entry = nullptr;

		CreatureArmorFixture()
		{
			auto* spell = project.spells.add(ShatterSpellId);
			spell->set_name("Armor Debuff");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_rank(1);
			spell->set_baseid(ShatterSpellId);
			spell->set_duration(static_cast<int32>(AuraDuration));

			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(static_cast<uint32>(aura_type::ModResistancePct));
			effect->set_miscvaluea(0);
			effect->set_targeta(spell_effect_targets::Caster);

			entry = project.units.add(1);
			entry->set_name("Test Creature");
			entry->set_minlevel(CreatureLevel);
			entry->set_maxlevel(CreatureLevel);
			entry->set_armor(TemplateArmor);
		}

		void UseStatFormula()
		{
			auto* unitClass = project.unitClasses.add(1);
			unitClass->set_name("Test Warrior");
			unitClass->set_internalname("test_warrior");
			unitClass->set_powertype(proto::StatConstants_PowerType_RAGE);
			unitClass->set_basemeleeattacktime(2000);
			for (uint32 level = 0; level < CreatureLevel; ++level)
			{
				auto* values = unitClass->add_levelbasevalues();
				values->set_health(220);
				values->set_mana(0);
				for (int i = 0; i < 5; ++i)
				{
					values->add_attributes(20);
				}
			}

			entry->set_unitclassid(1);
			entry->set_usestatbasedsystem(true);
			entry->set_elitestatmultiplier(1.0f);
			entry->set_basearmor(FormulaBaseArmor);
			entry->set_armorperlevel(0.0f);
		}

		std::shared_ptr<GameCreatureS> MakeCreature()
		{
			auto creature = std::make_shared<GameCreatureS>(project, timers, *entry);
			creature->Initialize();
			creature->SetEntry(*entry);
			return creature;
		}

		static std::shared_ptr<AuraContainer> MakeAura(GameCreatureS& owner, const proto::SpellEntry& spell, const uint64 caster, const int32 basePoints)
		{
			auto container = std::make_shared<AuraContainer>(owner, caster, spell, AuraDuration, 0);
			container->AddAuraEffect(spell.effects(0), basePoints);
			return container;
		}
	};

	uint32 ArmorOf(const GameCreatureS& creature)
	{
		return creature.Get<uint32>(object_fields::Armor);
	}
}

TEST_CASE_METHOD(CreatureArmorFixture, "Creature without armor modifiers keeps its template armor", "[creature_armor]")
{
	const auto creature = MakeCreature();
	CHECK(ArmorOf(*creature) == TemplateArmor);
}

TEST_CASE_METHOD(CreatureArmorFixture, "Percentage armor aura lowers creature armor and removal restores it", "[creature_armor]")
{
	const auto creature = MakeCreature();
	const auto* spell = project.spells.getById(ShatterSpellId);
	REQUIRE(spell);

	creature->ApplyAura(MakeAura(*creature, *spell, 11, -15));
	CHECK(ArmorOf(*creature) == 850);

	REQUIRE(creature->RemoveAuraBySpellId(ShatterSpellId, 11));
	CHECK(ArmorOf(*creature) == TemplateArmor);
}

TEST_CASE_METHOD(CreatureArmorFixture, "Armor auras from different casters multiply", "[creature_armor]")
{
	const auto creature = MakeCreature();
	const auto* spell = project.spells.getById(ShatterSpellId);
	REQUIRE(spell);

	creature->ApplyAura(MakeAura(*creature, *spell, 11, -10));
	creature->ApplyAura(MakeAura(*creature, *spell, 12, -10));
	CHECK(ArmorOf(*creature) == 810);

	REQUIRE(creature->RemoveAuraBySpellId(ShatterSpellId, 11));
	CHECK(ArmorOf(*creature) == 900);

	REQUIRE(creature->RemoveAuraBySpellId(ShatterSpellId, 12));
	CHECK(ArmorOf(*creature) == TemplateArmor);
}

TEST_CASE_METHOD(CreatureArmorFixture, "Stat-formula creature armor honours armor auras", "[creature_armor]")
{
	UseStatFormula();
	const auto creature = MakeCreature();
	const auto* spell = project.spells.getById(ShatterSpellId);
	REQUIRE(spell);
	REQUIRE(ArmorOf(*creature) == FormulaBaseArmor);

	creature->ApplyAura(MakeAura(*creature, *spell, 11, -15));
	CHECK(ArmorOf(*creature) == 340);

	REQUIRE(creature->RemoveAuraBySpellId(ShatterSpellId, 11));
	CHECK(ArmorOf(*creature) == FormulaBaseArmor);
}

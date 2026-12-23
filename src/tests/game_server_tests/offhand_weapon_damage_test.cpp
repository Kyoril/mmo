// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A WeaponPercentDamage effect with miscvaluea 1 deals off-hand weapon damage: the off-hand
// weapon's damage range times the offhand_damage_multiplier combat setting. miscvaluea 0 stays
// main hand. Without an off-hand weapon the effect deals nothing.

#include "catch.hpp"
#include "test_unit_factory.h"
#include "weapon_test_helpers.h"

#include "game_server/spells/spell_effects.h"
#include "game_server/spells/spell_cast_context.h"
#include "game_server/spells/spell_cast.h"
#include "game/spell_target_map.h"
#include "asio/io_service.hpp"

#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint32 OffhandItemId = 9100;
	constexpr uint32 MainhandDamage = 10;
	constexpr uint32 OffhandDamage = 20;
	constexpr uint32 VictimHealth = 1000;

	struct OffhandDamageFixture
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		std::shared_ptr<GamePlayerS> attacker;
		std::shared_ptr<GamePlayerS> victim;
		proto::SpellEntry spell = test::MakeSpell();
		SpellTargetMap targetMap;
		std::unique_ptr<SpellCast> cast;
		std::unique_ptr<SpellCastContext> castCtx;
		std::vector<GameObjectS*> targets;

		OffhandDamageFixture()
		{
			// Deterministic: no weapon crit roll, neither the base chance nor the 0.5 % of the test class's Agility.
			project.combatSettings.set_spell_weapon_default_crit_chance(0.0f);

			attacker = test::MakeUnit(project, timers);
			victim = test::MakeUnit(project, timers);
			project.classes.getById(1)->clear_meleecritsources();
			REQUIRE(attacker->GetMeleeCritChanceFromAttributes() == 0.0f);
			attacker->Set<uint64>(object_fields::Guid, 0x4001);
			victim->Set<uint64>(object_fields::Guid, 0x4002);
			victim->Set<uint32>(object_fields::MaxHealth, VictimHealth);
			victim->Set<uint32>(object_fields::Health, VictimHealth);
			victim->Set<int32>(object_fields::Armor, 0);

			SetMainhandRange();

			cast = std::make_unique<SpellCast>(timers, *attacker);
			castCtx = std::make_unique<SpellCastContext>(*cast, spell, targetMap);
			targets.push_back(victim.get());
		}

		/// Main hand range comes from the object fields, the off-hand from the equipped weapon.
		/// Equipping recomputes the fields, so this runs again afterwards.
		void SetMainhandRange()
		{
			attacker->Set<float>(object_fields::MinDamage, static_cast<float>(MainhandDamage));
			attacker->Set<float>(object_fields::MaxDamage, static_cast<float>(MainhandDamage));
			attacker->Set<float>(object_fields::AttackPower, 0.0f);
		}

		void EquipOffhand()
		{
			auto* item = weapon_tests::AddEquipItem(project, OffhandItemId, weapon_tests::ClassWeapon, 1);
			item->mutable_damage()->set_mindmg(static_cast<float>(OffhandDamage));
			item->mutable_damage()->set_maxdmg(static_cast<float>(OffhandDamage));
			item->set_delay(2000);
			item->set_durability(100);
			weapon_tests::Equip(*attacker, project, *item, player_equipment_slots::Offhand);
			REQUIRE(attacker->GetInventory().GetWeaponByAttackType(weapon_attack::OffhandAttack, true, true));
			SetMainhandRange();
		}

		proto::SpellEffect MakeEffect(const int32 miscA) const
		{
			proto::SpellEffect effect;
			effect.set_type(spell_effects::WeaponPercentDamage);
			effect.set_basepoints(100);
			effect.set_miscvaluea(miscA);
			return effect;
		}

		void Apply(const proto::SpellEffect& effect)
		{
			SpellEffectContext ctx{
				*castCtx, effect, effect.basepoints(), targets,
				[](GameUnitS&) -> AuraContainer&
				{
					FAIL("no auras expected");
					std::abort();
				},
				[](GameObjectS&) {}
			};
			SpellEffects::HandleWeaponPercentDamage(ctx);
		}

		uint32 DamageTaken() const
		{
			return VictimHealth - victim->Get<uint32>(object_fields::Health);
		}
	};
}

TEST_CASE_METHOD(OffhandDamageFixture, "A main hand weapon effect deals main hand damage only", "[offhand_damage]")
{
	EquipOffhand();

	Apply(MakeEffect(0));
	CHECK(DamageTaken() == MainhandDamage);
}

TEST_CASE_METHOD(OffhandDamageFixture, "A main hand and an off hand effect together deal 10 + 20 * offhand multiplier", "[offhand_damage]")
{
	EquipOffhand();
	REQUIRE(project.combatSettings.offhand_damage_multiplier() == Approx(0.5f));

	Apply(MakeEffect(0));
	Apply(MakeEffect(1));
	CHECK(DamageTaken() == 20u);
}

TEST_CASE_METHOD(OffhandDamageFixture, "An off hand effect follows the offhand damage multiplier", "[offhand_damage]")
{
	EquipOffhand();
	project.combatSettings.set_offhand_damage_multiplier(0.25f);

	Apply(MakeEffect(1));
	CHECK(DamageTaken() == 5u);
}

TEST_CASE_METHOD(OffhandDamageFixture, "An off hand effect without an off hand weapon deals nothing", "[offhand_damage]")
{
	REQUIRE_FALSE(attacker->GetInventory().GetWeaponByAttackType(weapon_attack::OffhandAttack, true, true));

	Apply(MakeEffect(1));
	CHECK(DamageTaken() == 0u);
}

TEST_CASE_METHOD(OffhandDamageFixture, "A broken off hand weapon counts as not equipped", "[offhand_damage]")
{
	EquipOffhand();
	const auto item = attacker->GetInventory().GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Offhand).GetAbsolute());
	REQUIRE(item);
	item->Set<uint32>(object_fields::Durability, 0);
	REQUIRE(item->IsBroken());

	Apply(MakeEffect(1));
	CHECK(DamageTaken() == 0u);

	Apply(MakeEffect(0));
	CHECK(DamageTaken() == MainhandDamage);
}

TEST_CASE_METHOD(OffhandDamageFixture, "A technique cuts its damage off once, after all percentages", "[weapon_damage_rounding]")
{
	uint32 expected = 17;
	SECTION("Without a percentage")
	{
	}

	SECTION("With 3 % more damage")
	{
		attacker->UpdateTotalPctPoints(unit_mods::Damage, 3.0f, true);
		expected = 18;
	}

	// The roll is drawn from [min, max + 1): this one always gives 17.5
	attacker->Set<float>(object_fields::MinDamage, 17.5f);
	attacker->Set<float>(object_fields::MaxDamage, 16.5f);
	Apply(MakeEffect(0));
	CHECK(DamageTaken() == expected);
}

TEST_CASE_METHOD(OffhandDamageFixture, "A small percentage raises the average damage of a technique with a weak weapon", "[weapon_damage_rounding]")
{
	attacker->UpdateTotalPctPoints(unit_mods::Damage, 3.0f, true);
	attacker->Set<float>(object_fields::MinDamage, 17.0f);
	attacker->Set<float>(object_fields::MaxDamage, 17.0f);

	constexpr uint32 Hits = 2000;
	victim->Set<uint32>(object_fields::MaxHealth, 100000);
	victim->Set<uint32>(object_fields::Health, 100000);
	for (uint32 i = 0; i < Hits; ++i)
	{
		Apply(MakeEffect(0));
	}

	// 17.51 to 18.54 before the cut: 17 or 18, on average 17.52
	const uint32 total = 100000 - victim->Get<uint32>(object_fields::Health);
	CHECK(total > Hits * 17 + Hits / 3);
	CHECK(total < Hits * 17 + Hits * 2 / 3);
}

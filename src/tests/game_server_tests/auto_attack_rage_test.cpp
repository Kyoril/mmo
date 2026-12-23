// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Rage from melee auto attacks is relative to the attacker's weapon potential:
// rage = rage_per_weapon_second x weapon speed (s) x (rolled damage before armor / average damage of
// the hand), the ratio clamped to [0, 3] and halved for off-hand swings. Absolute damage, target
// armor and the attacker's level do not matter.

#include "catch.hpp"
#include "test_unit_factory.h"

#include "game_server/spells/auto_attack_rage.h"
#include "game_server/spells/spell_effects.h"
#include "game_server/spells/spell_cast_context.h"
#include "game_server/spells/spell_cast.h"
#include "game/spell_target_map.h"
#include "asio/io_service.hpp"

#include <array>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace mmo;

TEST_CASE("A normal hit at the average roll gives rage per weapon second times the weapon speed", "[auto_attack_rage]")
{
	CHECK(CalculateAutoAttackRage(3.5f, 3.4f, 100.0f, 100.0f, false) == Approx(11.9f));
}

TEST_CASE("A roll above the average gives proportionally more rage", "[auto_attack_rage]")
{
	CHECK(CalculateAutoAttackRage(3.5f, 3.4f, 150.0f, 100.0f, false) == Approx(11.9f * 1.5f));
	CHECK(CalculateAutoAttackRage(3.5f, 3.4f, 50.0f, 100.0f, false) == Approx(11.9f * 0.5f));
}

TEST_CASE("An off-hand hit gives half the rage", "[auto_attack_rage]")
{
	CHECK(CalculateAutoAttackRage(3.5f, 3.4f, 100.0f, 100.0f, true) == Approx(11.9f * 0.5f));
}

TEST_CASE("The damage ratio is clamped to zero and three", "[auto_attack_rage]")
{
	CHECK(CalculateAutoAttackRage(3.5f, 2.0f, 1000.0f, 100.0f, false) == Approx(3.5f * 2.0f * 3.0f));
	CHECK(CalculateAutoAttackRage(3.5f, 2.0f, -10.0f, 100.0f, false) == Approx(0.0f));
	CHECK(CalculateAutoAttackRage(3.5f, 2.0f, 100.0f, 0.0f, false) == Approx(0.0f));
}

TEST_CASE("The rage per weapon second combat setting defaults to 3.5", "[auto_attack_rage]")
{
	const proto::CombatSettings settings;
	CHECK(settings.rage_per_weapon_second() == Approx(3.5f));
}

namespace
{
	constexpr uint32 WeaponDamage = 100;
	constexpr uint32 WeaponSpeedMs = 4000;
	constexpr uint32 VictimHealth = 1000000;

	/// Swings an auto-attack spell at a victim many times and records the rage gained on swings
	/// that landed as a normal hit (dealt exactly the armor reduced weapon damage).
	struct AutoAttackRageScenario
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

		AutoAttackRageScenario(const uint32 attackerLevel, const int32 victimArmor)
		{
			attacker = test::MakeUnit(project, timers, attackerLevel);
			victim = test::MakeUnit(project, timers, attackerLevel - 1);
			attacker->Set<uint64>(object_fields::Guid, 0x5001);
			victim->Set<uint64>(object_fields::Guid, 0x5002);

			attacker->Set<uint32>(object_fields::PowerType, power_type::Rage);
			attacker->Set<uint32>(object_fields::MaxRage, 100);
			attacker->Set<int32>(object_fields::Rage, 0);
			attacker->SetBaseAttackTime(WeaponSpeedMs);
			attacker->Set<float>(object_fields::MinDamage, static_cast<float>(WeaponDamage));
			attacker->Set<float>(object_fields::MaxDamage, static_cast<float>(WeaponDamage));
			attacker->Set<float>(object_fields::AttackPower, 0.0f);

			victim->Set<uint32>(object_fields::MaxHealth, VictimHealth);
			victim->Set<uint32>(object_fields::Health, VictimHealth);
			victim->Set<int32>(object_fields::Armor, victimArmor);

			spell.set_id(6);
			spell.set_attributes(1, spell_attributes_b::AutoRepeat);

			cast = std::make_unique<SpellCast>(timers, *attacker);
			castCtx = std::make_unique<SpellCastContext>(*cast, spell, targetMap);
			targets.push_back(victim.get());
		}

		void Swing()
		{
			proto::SpellEffect effect;
			effect.set_type(spell_effects::WeaponPercentDamage);
			effect.set_basepoints(100);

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

		/// Swings until a normal hit landed and returns the rage it gave.
		int32 RageFromNormalHit()
		{
			const uint32 normalDamage = victim->CalculateArmorReducedDamage(attacker->GetLevel(), WeaponDamage);
			for (int i = 0; i < 500; ++i)
			{
				attacker->Set<int32>(object_fields::Rage, 0);
				const uint32 healthBefore = victim->Get<uint32>(object_fields::Health);
				Swing();
				const uint32 dealt = healthBefore - victim->Get<uint32>(object_fields::Health);
				if (dealt == normalDamage)
				{
					return attacker->Get<int32>(object_fields::Rage);
				}
			}

			FAIL("no normal hit landed");
			return -1;
		}
	};
}

TEST_CASE("An auto-attack normal hit gives rage from the weapon speed, not the damage", "[auto_attack_rage]")
{
	AutoAttackRageScenario scenario(10, 0);

	// 3.5 rage per weapon second x 4 s
	CHECK(scenario.RageFromNormalHit() == 14);
}

TEST_CASE("Auto-attack rage is independent of the target's armor", "[auto_attack_rage]")
{
	AutoAttackRageScenario unarmored(10, 0);
	AutoAttackRageScenario armored(10, 2000);
	REQUIRE(armored.victim->CalculateArmorReducedDamage(10, WeaponDamage) < WeaponDamage);

	CHECK(unarmored.RageFromNormalHit() == 14);
	CHECK(armored.RageFromNormalHit() == 14);
}

TEST_CASE("Auto-attack rage is independent of the attacker's level", "[auto_attack_rage]")
{
	AutoAttackRageScenario low(5, 0);
	AutoAttackRageScenario high(60, 0);

	CHECK(low.RageFromNormalHit() == 14);
	CHECK(high.RageFromNormalHit() == 14);
}

namespace
{
	/// Swings with a weapon of 17 damage and counts the damage of the hits that are neither critical nor blocked.
	/// @returns The hits for 17, for 18 and for any other amount.
	std::array<uint32, 3> SwingWeakWeapon(AutoAttackRageScenario& scenario)
	{
		scenario.attacker->Set<float>(object_fields::MinDamage, 17.0f);
		scenario.attacker->Set<float>(object_fields::MaxDamage, 17.0f);

		std::array<uint32, 3> hits{};
		for (uint32 i = 0; i < 2000; ++i)
		{
			const uint32 healthBefore = scenario.victim->Get<uint32>(object_fields::Health);
			scenario.Swing();
			const uint32 dealt = healthBefore - scenario.victim->Get<uint32>(object_fields::Health);
			if (dealt == 17 || dealt == 18)
			{
				++hits[dealt - 17];
			}
			else if (dealt != 0 && dealt < 25)
			{
				++hits[2];
			}
		}
		return hits;
	}
}

TEST_CASE("White hits are cut off once, after all percentages", "[weapon_damage_rounding]")
{
	// The victim is one level below the attacker, so there are no glancing blows
	AutoAttackRageScenario scenario(10, 0);

	SECTION("Without a percentage")
	{
		const auto [seventeen, eighteen, other] = SwingWeakWeapon(scenario);
		CHECK(seventeen > 0);
		CHECK(eighteen == 0);
		CHECK(other == 0);
	}

	SECTION("With 3 % more damage")
	{
		// 17.51 to 18.54 before the cut
		scenario.attacker->UpdateTotalPctPoints(unit_mods::Damage, 3.0f, true);
		const auto [seventeen, eighteen, other] = SwingWeakWeapon(scenario);
		CHECK(eighteen > seventeen / 2);
		CHECK(seventeen > eighteen / 2);
		CHECK(other == 0);
	}
}

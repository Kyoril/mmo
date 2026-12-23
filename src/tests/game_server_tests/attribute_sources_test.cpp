// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "test_unit_factory.h"

#include "game_server/objects/game_creature_s.h"
#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "game_server/spells/spell_cast.h"
#include "game_server/spells/spell_cast_context.h"
#include "game_server/spells/spell_effects.h"
#include "game/aura.h"
#include "game/object_type_id.h"
#include "game/spell_target_map.h"
#include "shared/proto_data/unit_classes.pb.h"
#include "shared/proto_data/units.pb.h"
#include "asio/io_service.hpp"

#include "catch.hpp"

#include <cstdlib>
#include <memory>
#include <vector>

using namespace mmo;
using namespace mmo::test;

// Attribute ratio sources turn attribute points into derived values. A source may name a neutral
// value ("above"): only the points above it count then, and fewer points never cost anything.
// Without one a source adds value / pointsPer, negative values included.

namespace
{
	constexpr uint32 TestAttribute = 6;

	template<typename TSource>
	google::protobuf::RepeatedPtrField<TSource> MakeSources(const uint32 attribute, const float above)
	{
		google::protobuf::RepeatedPtrField<TSource> sources;
		auto* source = sources.Add();
		source->set_attribute(attribute);
		source->set_pointsper(2.0f);
		if (above != 0.0f)
		{
			source->set_above(above);
		}

		return sources;
	}

	/// Gives the unit the same amount of the test attribute in its modifiers and its replicated field.
	void SetTestAttribute(GamePlayerS& unit, const int32 value)
	{
		unit.SetModifierValue(GameUnitS::GetUnitModByStat(TestAttribute), unit_mod_type::TotalValue, static_cast<float>(value));
		unit.Set<uint32>(object_fields::Stat + TestAttribute, static_cast<uint32>(value));
	}
}

TEST_CASE("An attribute source only counts the points above its neutral value", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::AttributeRatioSource>(TestAttribute, 20.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(3.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(3.0f));

	SetTestAttribute(*unit, 20);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(0.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(0.0f));

	SetTestAttribute(*unit, 12);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(0.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(0.0f));
}

TEST_CASE("An attribute source without a neutral value counts every point", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::AttributeRatioSource>(TestAttribute, 0.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(13.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(13.0f));

	// A modifier value can be pushed below zero and then lowers the derived value.
	unit->SetModifierValue(GameUnitS::GetUnitModByStat(TestAttribute), unit_mod_type::TotalValue, -10.0f);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(-5.0f));
}

TEST_CASE("An attribute source naming an unknown attribute slot is ignored", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::AttributeRatioSource>(10, 0.0f);

	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(0.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(0.0f));
}

TEST_CASE("An attribute source with 0 points per point is ignored", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	auto sources = MakeSources<proto::AttributeRatioSource>(TestAttribute, 20.0f);
	sources.Mutable(0)->set_pointsper(0.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == 0.0f);
	CHECK(unit->SumAttributeFieldRatios(sources) == 0.0f);
}

TEST_CASE("Unit class attribute sources support a neutral value too", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	const auto sources = MakeSources<proto::UnitClassAttributeRatioSource>(TestAttribute, 20.0f);

	SetTestAttribute(*unit, 26);
	CHECK(unit->SumAttributeModifierRatios(sources) == Approx(3.0f));
	CHECK(unit->SumAttributeFieldRatios(sources) == Approx(3.0f));
}

TEST_CASE("A block value source only counts the points above its neutral value", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	REQUIRE(unit->GetBlockValue() == Approx(0.0f));

	auto* source = project.classes.getById(1)->add_blockvaluestatsources();
	source->set_statid(TestAttribute);
	source->set_factor(0.5f);
	source->set_above(20.0f);

	SetTestAttribute(*unit, 20);
	CHECK(unit->GetBlockValue() == Approx(0.0f));
	SetTestAttribute(*unit, 28);
	CHECK(unit->GetBlockValue() == Approx(4.0f));
	SetTestAttribute(*unit, 10);
	CHECK(unit->GetBlockValue() == Approx(0.0f));

	// Without a neutral value every point counts.
	source->clear_above();
	SetTestAttribute(*unit, 28);
	CHECK(unit->GetBlockValue() == Approx(14.0f));
	SetTestAttribute(*unit, 10);
	CHECK(unit->GetBlockValue() == Approx(5.0f));
}

TEST_CASE("Attack power and armor sources support a neutral value too", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto unit = MakeUnit(project, timers);
	auto* cls = project.classes.getById(1);
	std::vector<proto::AttackPowerStatSource*> sources{ cls->add_attackpowerstatsources(), cls->add_armorstatsources() };
	for (auto* source : sources)
	{
		source->set_statid(TestAttribute);
		source->set_factor(2.0f);
	}

	SetTestAttribute(*unit, 28);
	unit->UpdateDamage();
	unit->UpdateArmor();
	CHECK(unit->Get<float>(object_fields::AttackPower) == Approx(56.0f));
	CHECK(unit->Get<int32>(object_fields::Armor) == 56);

	for (auto* source : sources)
	{
		source->set_above(20.0f);
	}
	unit->UpdateDamage();
	unit->UpdateArmor();
	CHECK(unit->Get<float>(object_fields::AttackPower) == Approx(16.0f));
	CHECK(unit->Get<int32>(object_fields::Armor) == 16);
}

// The effects attributes have on a player, with the factors of the design: only the points above 20
// count, and only players get them.

namespace
{
	constexpr uint32 Might = 5;
	constexpr uint32 Finesse = 6;
	constexpr uint32 Fervor = 8;
	constexpr uint32 Instinct = 9;

	constexpr float Neutral = 20.0f;
	constexpr uint32 AttackSpellId = 920;
	constexpr uint32 TargetHealth = 100000;

	template<typename TSource>
	void AddSource(TSource* source, const uint32 attribute, const float pointsPer)
	{
		source->set_attribute(attribute);
		source->set_pointsper(pointsPer);
		source->set_above(Neutral);
	}

	/// Raises an attribute the test class has no base value for, which also refreshes the stats.
	void RaiseAttribute(GameUnitS& unit, const uint32 attribute, const float value)
	{
		unit.UpdateModifierValue(GameUnitS::GetUnitModByStat(attribute), unit_mod_type::TotalValue, value, true);
	}

	/// Two players of a class that has every attribute source the design names, one attacking the other.
	struct AttributeEffectScenario
	{
		asio::io_service io;
		TimerQueue timers{ io };
		proto::Project project;
		std::shared_ptr<GamePlayerS> attacker;
		std::shared_ptr<GamePlayerS> victim;
		SpellTargetMap targetMap;
		std::unique_ptr<SpellCast> cast;
		std::unique_ptr<SpellCastContext> castCtx;
		std::vector<GameObjectS*> targets;

		AttributeEffectScenario()
		{
			attacker = MakeUnit(project, timers, 10);
			victim = MakeUnit(project, timers, 9);
			attacker->Set<uint64>(object_fields::Guid, 0x6001);
			victim->Set<uint64>(object_fields::Guid, 0x6002);

			auto* cls = project.classes.getById(1);
			AddSource(cls->add_spelldamagesources(), Might, 1.25f);
			AddSource(cls->add_healingsources(), Might, 1.25f);
			AddSource(cls->add_spellcritsources(), Finesse, 1.5f);
			AddSource(cls->add_meleecritsources(), Finesse, 1.5f);
			AddSource(cls->add_critdamagesources(), Finesse, 1.0f);
			AddSource(cls->add_ragegenerationsources(), Fervor, 2.0f / 3.0f);
			AddSource(cls->add_energyregensources(), Fervor, 2.0f / 3.0f);
			AddSource(cls->add_crittakensources(), Instinct, 3.0f);

			auto* spell = project.spells.add(AttackSpellId);
			spell->set_name("Test Attack");
			spell->add_attributes(0);
			spell->add_attributes(0);
		}

		/// Sets the configured base crit chance of direct spells, heals and weapon techniques.
		void SetBaseCritChance(const float chance)
		{
			project.combatSettings.set_spell_default_crit_chance(chance);
			project.combatSettings.set_spell_weapon_default_crit_chance(chance);
		}

		/// Makes the victim a fresh, unarmored target.
		void ResetVictim()
		{
			victim->Set<uint32>(object_fields::MaxHealth, TargetHealth);
			victim->Set<uint32>(object_fields::Health, TargetHealth);
			victim->Set<int32>(object_fields::Armor, 0);
		}

		/// Runs one effect of the given spell against the victim, cast by the attacker unless another
		///	caster is named.
		void Run(void (*handler)(SpellEffectContext&), const proto::SpellEntry& spell, const proto::SpellEffect& effect, GameUnitS* caster = nullptr)
		{
			cast = std::make_unique<SpellCast>(timers, caster ? *caster : *attacker);
			castCtx = std::make_unique<SpellCastContext>(*cast, spell, targetMap);
			targets.assign(1, victim.get());

			SpellEffectContext ctx{
				*castCtx, effect, effect.basepoints(), targets,
				[](GameUnitS&) -> AuraContainer&
				{
					FAIL("no auras expected");
					std::abort();
				},
				[](GameObjectS&) {}
			};
			handler(ctx);
		}

		/// @returns The damage a direct spell of 100 base points deals.
		uint32 SpellHit()
		{
			ResetVictim();
			proto::SpellEffect effect;
			effect.set_basepoints(100);
			Run(&SpellEffects::HandleSchoolDamage, *project.spells.getById(AttackSpellId), effect);
			return TargetHealth - victim->GetHealth();
		}

		/// @returns The health a heal of 100 base points restores.
		uint32 Heal()
		{
			ResetVictim();
			victim->Set<uint32>(object_fields::Health, 1000);
			proto::SpellEffect effect;
			effect.set_basepoints(100);
			Run(&SpellEffects::HandleHeal, *project.spells.getById(AttackSpellId), effect);
			return victim->GetHealth() - 1000;
		}

		/// @returns The damage a weapon technique of 100 weapon damage deals, cast by the attacker unless
		///	another caster is named.
		uint32 Technique(GameUnitS* caster = nullptr)
		{
			ResetVictim();
			GameUnitS& unit = caster ? *caster : *attacker;
			unit.Set<float>(object_fields::MinDamage, 100.0f);
			unit.Set<float>(object_fields::MaxDamage, 100.0f);
			proto::SpellEffect effect;
			effect.set_type(spell_effects::WeaponPercentDamage);
			effect.set_basepoints(100);
			Run(&SpellEffects::HandleWeaponPercentDamage, *project.spells.getById(AttackSpellId), effect, caster);
			return TargetHealth - victim->GetHealth();
		}

		/// Swings the configured auto-attack spell until a swing lands as a critical hit.
		/// @returns The damage of that swing.
		uint32 AutoAttackCrit()
		{
			proto::SpellEntry autoAttack = MakeSpell();
			autoAttack.set_id(6);
			autoAttack.set_attributes(1, spell_attributes_b::AutoRepeat);

			proto::SpellEffect effect;
			effect.set_type(spell_effects::WeaponPercentDamage);
			effect.set_basepoints(100);

			attacker->Set<float>(object_fields::MinDamage, 100.0f);
			attacker->Set<float>(object_fields::MaxDamage, 100.0f);

			// Misses, dodges and glancing blows come first in the attack table; only a crit deals
			// clearly more than the weapon damage.
			for (int i = 0; i < 500; ++i)
			{
				ResetVictim();
				Run(&SpellEffects::HandleWeaponPercentDamage, autoAttack, effect);
				const uint32 dealt = TargetHealth - victim->GetHealth();
				if (dealt > 101)
				{
					return dealt;
				}
			}

			FAIL("no critical hit landed");
			return 0;
		}
	};

	/// A unit with a fixed crit damage bonus. GamePlayerS is final, and only a subclass can set the
	/// victim of a swing without a world instance.
	class SwingingUnit final : public GameUnitS
	{
	public:
		SwingingUnit(const proto::Project& project, TimerQueue& timers)
			: GameUnitS(project, timers)
		{
		}

		const String& GetName() const override { return m_name; }

		float GetCritDamageBonusFromAttributes() const override { return 15.0f; }

		/// Stands in for StartAttack, which needs a world instance.
		void Attack(const std::shared_ptr<GameUnitS>& victim) { SetVictim(victim); }

	private:
		String m_name = "SwingingUnit";
	};

	/// An aura effect that is on the unit as long as this object lives.
	class UnitAura final
	{
	public:
		UnitAura(GameUnitS& owner, TimerQueue& timers, const aura_type::Type type, const int32 basePoints)
			: m_container(owner, 0, m_spell, 0, 0)
			, m_effectEntry(MakeEffect(type))
			, m_effect(m_container, m_effectEntry, timers, basePoints)
		{
			m_effect.HandleEffect(true);
		}

		~UnitAura() { m_effect.HandleEffect(false); }

	private:
		static proto::SpellEffect MakeEffect(const aura_type::Type type)
		{
			proto::SpellEffect effect;
			effect.set_aura(static_cast<uint32>(type));
			return effect;
		}

		proto::SpellEntry m_spell = MakeSpell();
		AuraContainer m_container;
		proto::SpellEffect m_effectEntry;
		AuraEffect m_effect;
	};
}

TEST_CASE("Might adds spell damage and healing", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	GamePlayerS& unit = *scenario.attacker;

	RaiseAttribute(unit, Might, 35.0f);
	CHECK(unit.Get<float>(object_fields::SpellDamage) == Approx(12.0f));
	CHECK(unit.Get<float>(object_fields::SpellHealing) == Approx(12.0f));

	// The attribute part is rebuilt on every refresh, not added again.
	unit.RefreshStats();
	CHECK(unit.Get<float>(object_fields::SpellDamage) == Approx(12.0f));
	CHECK(unit.Get<float>(object_fields::SpellHealing) == Approx(12.0f));

	// Flat bonuses of auras stay on top.
	unit.UpdateModifierValue(unit_mods::SpellDamage, unit_mod_type::TotalValue, 8.0f, true);
	unit.UpdateModifierValue(unit_mods::HealingDone, unit_mod_type::TotalValue, 8.0f, true);
	CHECK(unit.Get<float>(object_fields::SpellDamage) == Approx(20.0f));
	CHECK(unit.Get<float>(object_fields::SpellHealing) == Approx(20.0f));
}

TEST_CASE("Finesse raises the replicated spell and melee crit chance", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	GamePlayerS& unit = *scenario.attacker;
	unit.RefreshStats();
	const float spellCrit = unit.Get<float>(object_fields::SpellCritChance);
	const float meleeCrit = unit.Get<float>(object_fields::MeleeCritChance);

	RaiseAttribute(unit, Finesse, 35.0f);
	CHECK(unit.Get<float>(object_fields::SpellCritChance) == Approx(spellCrit + 10.0f));
	CHECK(unit.Get<float>(object_fields::MeleeCritChance) == Approx(meleeCrit + 10.0f));
}

TEST_CASE("Direct spells, heals and weapon techniques roll the attribute crit chance", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	scenario.SetBaseCritChance(0.0f);

	// The crit damage source is not under test here.
	scenario.project.classes.getById(1)->clear_critdamagesources();

	CHECK(scenario.SpellHit() == 100);
	CHECK(scenario.Heal() == 100);
	CHECK(scenario.Technique() == 100);

	// 150 points above neutral are 100 % crit chance.
	RaiseAttribute(*scenario.attacker, Finesse, 170.0f);
	CHECK(scenario.SpellHit() == 150);
	CHECK(scenario.Heal() == 200);
	CHECK(scenario.Technique() == 200);
}

TEST_CASE("Direct hits pick their crit chance by effect, not by the spell's damage class", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	scenario.project.classes.getById(1)->clear_critdamagesources();
	auto* spell = scenario.project.spells.getById(AttackSpellId);

	scenario.project.combatSettings.set_spell_default_crit_chance(0.0f);
	scenario.project.combatSettings.set_spell_weapon_default_crit_chance(100.0f);
	spell->set_dmgclass(spell_dmg_class::Melee);
	CHECK(scenario.SpellHit() == 100);
	CHECK(scenario.Heal() == 100);

	spell->set_dmgclass(spell_dmg_class::Magic);
	CHECK(scenario.Technique() == 200);
}

TEST_CASE("Finesse raises the damage of critical hits", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	scenario.SetBaseCritChance(100.0f);
	RaiseAttribute(*scenario.attacker, Finesse, 35.0f);
	scenario.attacker->ModifyMeleeCritChanceBonus(100.0f, true);

	CHECK(scenario.SpellHit() == 165);
	CHECK(scenario.Heal() == 215);
	CHECK(scenario.Technique() == 215);
	CHECK(scenario.AutoAttackCrit() == 215);
}

TEST_CASE("ModCritDamageBonus adds to the attribute crit damage of every critical hit", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	scenario.SetBaseCritChance(100.0f);
	RaiseAttribute(*scenario.attacker, Finesse, 35.0f);
	scenario.attacker->ModifyMeleeCritChanceBonus(100.0f, true);

	const UnitAura aura(*scenario.attacker, scenario.timers, aura_type::ModCritDamageBonus, 10);
	CHECK(scenario.SpellHit() == 175);
	CHECK(scenario.Heal() == 225);
	CHECK(scenario.Technique() == 225);
	CHECK(scenario.AutoAttackCrit() == 225);
}

TEST_CASE("The auto-attack without a spell adds the crit damage of attributes and auras", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	const auto attacker = std::make_shared<SwingingUnit>(project, timers);
	const auto victim = std::make_shared<SwingingUnit>(project, timers);
	attacker->Initialize();
	victim->Initialize();
	attacker->Set<uint64>(object_fields::Guid, 0x6003);
	victim->Set<uint64>(object_fields::Guid, 0x6004);
	attacker->Set<uint32>(object_fields::Level, 10);
	victim->Set<uint32>(object_fields::Level, 9);
	attacker->Set<uint32>(object_fields::Health, 100);
	attacker->Set<float>(object_fields::MinDamage, 100.0f);
	attacker->Set<float>(object_fields::MaxDamage, 100.0f);
	attacker->ModifyMeleeCritChanceBonus(100.0f, true);
	// Facing 0 looks along +X, so the victim stands right in front.
	victim->Relocate(Vector3(0.5f, 0.0f, 0.0f), Radian(0.0f));
	attacker->Attack(victim);

	const int32 auraBonus = GENERATE(0, 10);
	const UnitAura aura(*attacker, timers, aura_type::ModCritDamageBonus, auraBonus);

	uint32 dealt = 0;
	for (int i = 0; i < 500 && dealt <= 101; ++i)
	{
		victim->Set<uint32>(object_fields::MaxHealth, TargetHealth);
		victim->Set<uint32>(object_fields::Health, TargetHealth);
		attacker->OnAttackSwing();
		dealt = TargetHealth - victim->GetHealth();
	}

	// The swing rolls between 100 and 101 damage.
	CHECK(dealt >= 215u + auraBonus);
	CHECK(dealt <= 217u + auraBonus);
}

TEST_CASE("Fervor raises rage generation and energy regeneration", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	GamePlayerS& unit = *scenario.attacker;
	CHECK(unit.GetPowerRegenPerSecond(power_type::Energy) == Approx(10.0f));

	RaiseAttribute(unit, Fervor, 35.0f);
	CHECK(unit.GetPowerRegenPerSecond(power_type::Energy) == Approx(12.25f));

	unit.Set<uint32>(object_fields::PowerType, power_type::Rage);
	unit.Set<uint32>(object_fields::MaxRage, 1000);
	unit.Set<int32>(object_fields::Rage, 0);
	unit.SetBaseAttackTime(4000);

	// A swing is worth 3.5 x 4 = 14 rage, so 17.15 here: ten of them keep their fractions.
	for (int i = 0; i < 10; ++i)
	{
		unit.GainAutoAttackRage(weapon_attack::BaseAttack, 100.0f, 100.0f);
	}
	CHECK(unit.Get<int32>(object_fields::Rage) == 171);

	// Rage from damage taken at level 10, rounded down.
	const float conversion = static_cast<float>((0.0091107836 * 10 * 10) + 3.225598133 * 10) + 4.2652911f;
	const float baseRage = 600.0f / conversion * 2.5f;
	REQUIRE(static_cast<int32>(baseRage * 1.225f) > static_cast<int32>(baseRage));

	unit.Set<uint32>(object_fields::MaxHealth, TargetHealth);
	unit.Set<uint32>(object_fields::Health, TargetHealth);
	unit.Set<int32>(object_fields::Rage, 0);
	unit.Damage(600, spell_school::Normal, nullptr, damage_type::AttackSwing);
	CHECK(unit.Get<int32>(object_fields::Rage) == static_cast<int32>(baseRage * 1.225f));
}

TEST_CASE("ModRageGenerationPct adds to the rage bonus of Fervor", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	GamePlayerS& unit = *scenario.attacker;
	RaiseAttribute(unit, Fervor, 35.0f);
	const UnitAura aura(unit, scenario.timers, aura_type::ModRageGenerationPct, 5);
	CHECK(unit.GetRageGenerationBonusPct() == Approx(27.5f));

	unit.Set<uint32>(object_fields::PowerType, power_type::Rage);
	unit.Set<uint32>(object_fields::MaxRage, 1000);
	unit.Set<int32>(object_fields::Rage, 0);
	unit.SetBaseAttackTime(4000);

	// 14 rage per swing x 1.275 = 17.85
	for (int i = 0; i < 10; ++i)
	{
		unit.GainAutoAttackRage(weapon_attack::BaseAttack, 100.0f, 100.0f);
	}
	CHECK(unit.Get<int32>(object_fields::Rage) == 178);

	const float conversion = static_cast<float>((0.0091107836 * 10 * 10) + 3.225598133 * 10) + 4.2652911f;
	const float baseRage = 1200.0f / conversion * 2.5f;
	REQUIRE(static_cast<int32>(baseRage * 1.275f) > static_cast<int32>(baseRage * 1.225f));

	unit.Set<uint32>(object_fields::MaxHealth, TargetHealth);
	unit.Set<uint32>(object_fields::Health, TargetHealth);
	unit.Set<int32>(object_fields::Rage, 0);
	unit.Damage(1200, spell_school::Normal, nullptr, damage_type::AttackSwing);
	CHECK(unit.Get<int32>(object_fields::Rage) == static_cast<int32>(baseRage * 1.275f));
}

TEST_CASE("Instinct lowers the chance to be critically hit", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	GamePlayerS& attacker = *scenario.attacker;
	GamePlayerS& victim = *scenario.victim;
	attacker.Set<uint32>(object_fields::Level, victim.GetLevel());

	// 5 % base plus 0.5 % from the test class's agility source.
	const float base = attacker.CriticalHitChance(victim, weapon_attack::BaseAttack);
	REQUIRE(base == Approx(5.5f));
	RaiseAttribute(victim, Instinct, 35.0f);

	const auto critAgainstVictim = [&](const float attackerChance)
	{
		const float bonus = attackerChance - base;
		attacker.ModifyMeleeCritChanceBonus(bonus, true);
		const float chance = attacker.CriticalHitChance(victim, weapon_attack::BaseAttack);
		attacker.ModifyMeleeCritChanceBonus(bonus, false);
		return chance;
	};

	CHECK(critAgainstVictim(3.0f) == Approx(0.0f));
	CHECK(critAgainstVictim(5.0f) == Approx(0.0f));
	CHECK(critAgainstVictim(12.0f) == Approx(7.0f));

	// A sitting victim is still an easy target.
	victim.ModifyCritChanceTakenBonus(100.0f, true);
	CHECK(critAgainstVictim(5.0f) >= 95.0f);
	victim.ModifyCritChanceTakenBonus(100.0f, false);

	// Spells and weapon techniques honor it too: below the reduction they never crit.
	scenario.SetBaseCritChance(4.0f);
	for (int i = 0; i < 300; ++i)
	{
		REQUIRE(scenario.SpellHit() == 100);
		REQUIRE(scenario.Technique() == 100);
	}
}

TEST_CASE("Creatures get no attribute effects", "[attribute_sources]")
{
	asio::io_service io;
	TimerQueue timers{ io };
	proto::Project project;
	auto* unitClass = project.unitClasses.add(1);
	unitClass->set_name("Test");
	unitClass->set_internalname("test");
	unitClass->set_powertype(proto::StatConstants_PowerType_MANA);
	auto* values = unitClass->add_levelbasevalues();
	values->set_health(100);
	values->set_mana(100);
	auto* entry = project.units.add(1);
	entry->set_name("Test Creature");
	entry->set_minlevel(1);
	entry->set_maxlevel(1);
	entry->set_unitclassid(1);
	entry->set_usestatbasedsystem(true);
	entry->set_regeneration(2);	// regeneration_flags::Power

	const auto creature = std::make_shared<GameCreatureS>(project, timers, *entry);
	creature->Initialize();
	creature->SetEntry(*entry);
	for (const uint32 attribute : { Might, Finesse, Fervor, Instinct })
	{
		RaiseAttribute(*creature, attribute, 35.0f);
	}
	creature->UpdateCombatStatFields();

	CHECK(creature->Get<float>(object_fields::SpellDamage) == Approx(0.0f));
	CHECK(creature->Get<float>(object_fields::SpellHealing) == Approx(0.0f));
	CHECK(creature->Get<float>(object_fields::SpellCritChance) == Approx(5.0f));
	CHECK(creature->Get<float>(object_fields::MeleeCritChance) == Approx(5.0f));
	CHECK(creature->GetCritChanceTakenBonus() == Approx(0.0f));
	CHECK(creature->GetPowerRegenPerSecond(power_type::Energy) == Approx(10.0f));
	CHECK(creature->GetCritDamageBonusFromAttributes() == Approx(0.0f));
	CHECK(creature->GetRageGenerationBonusPct() == Approx(0.0f));
}

TEST_CASE("Creature weapon techniques roll without the attribute crit chance", "[attribute_sources]")
{
	AttributeEffectScenario scenario;
	scenario.SetBaseCritChance(0.0f);

	// The creature's unit class grants 150 points above neutral at 1.5 per percent: 100 % crit.
	auto* unitClass = scenario.project.unitClasses.add(1);
	unitClass->set_name("Test");
	unitClass->set_internalname("test");
	unitClass->set_powertype(proto::StatConstants_PowerType_MANA);
	auto* values = unitClass->add_levelbasevalues();
	values->set_health(100);
	values->set_mana(100);
	AddSource(unitClass->add_meleecritsources(), Finesse, 1.5f);
	auto* entry = scenario.project.units.add(1);
	entry->set_name("Test Creature");
	entry->set_minlevel(1);
	entry->set_maxlevel(1);
	entry->set_unitclassid(1);
	entry->set_usestatbasedsystem(true);

	const auto creature = std::make_shared<GameCreatureS>(scenario.project, scenario.timers, *entry);
	creature->Initialize();
	creature->SetEntry(*entry);
	creature->Set<uint64>(object_fields::Guid, 0x6005);
	RaiseAttribute(*creature, Finesse, 170.0f);
	REQUIRE(static_cast<const GameUnitS&>(*creature).GetMeleeCritChanceFromAttributes() == Approx(100.0f));

	for (int i = 0; i < 20; ++i)
	{
		REQUIRE(scenario.Technique(creature.get()) == 100);
	}
}

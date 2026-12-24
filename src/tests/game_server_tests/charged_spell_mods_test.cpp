// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Charged spell modifiers ("your next spell ...") belong to the cast that uses them: a cast notes them when it starts,
// all of its hits, projectiles and channel ticks profit, and it uses one charge when it goes off. Also covers what a
// refreshed periodic effect takes over from the new cast, and the live percentage on periodic damage.

#include "base/clock.h"
#include "game/aura.h"
#include "game/spell.h"
#include "game_server/spells/aura_container.h"
#include "shared/proto_data/spells.pb.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include <functional>
#include <optional>

using namespace mmo;

namespace
{
	constexpr uint64 BoltFamily = 0x1;
	constexpr uint64 OtherFamily = 0x2;

	constexpr uint32 BoltId = 3000;
	constexpr uint32 OtherId = 3001;
	constexpr uint32 BuffId = 3002;
	constexpr uint32 SubSpellId = 3003;
	constexpr uint32 PeriodicId = 3004;
	constexpr uint32 PeriodicBonusId = 3005;
	constexpr uint32 PeriodicBonusTwoId = 3006;

	constexpr uint32 DummyUnitId = 1990;
	constexpr uint32 DummyFactionTemplate = 90;
	constexpr uint32 DummyHealth = 100000;
	constexpr uint32 BaseDamage = 100;

	struct ChargedModFixture : pet_tests::PersistentPetFixture
	{
		ChargedModFixture()
		{
			for (auto& levelValues : *mainClass->mutable_levelbasevalues())
			{
				levelValues.set_mana(1000);
			}
			project.combatSettings.set_spell_default_crit_chance(0.0f);
			project.combatSettings.set_spell_weapon_default_crit_chance(0.0f);

			auto* dummyFaction = project.factionTemplates.add(DummyFactionTemplate);
			dummyFaction->set_name("Dummies");
			dummyFaction->set_flags(0);
			dummyFaction->set_faction(2);
			dummyUnit = AddUnitEntry(DummyUnitId, "Training Dummy", 2);
			dummyUnit->set_factiontemplate(DummyFactionTemplate);
			dummyUnit->set_meleeattacktime(3600000);
			dummyUnit->set_minmeleedmg(0.0f);
			dummyUnit->set_maxmeleedmg(0.0f);

			player = SpawnPlayer(8);
			target = SpawnDummy(Vector3(3.0f, 0.0f, 0.0f));
		}

		std::shared_ptr<GameCreatureS> SpawnDummy(const Vector3& position)
		{
			auto creature = SpawnCreature(*dummyUnit, position);
			creature->Set<int32>(object_fields::Armor, 0);
			creature->Set<uint32>(object_fields::MaxHealth, DummyHealth);
			creature->Set<uint32>(object_fields::Health, DummyHealth);
			return creature;
		}

		proto::SpellEntry& AddSpell(const uint32 id, const uint64 family)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Spell " + std::to_string(id));
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_baseid(id);
			spell->set_familyflags(family);
			return *spell;
		}

		static proto::SpellEffect& AddEffect(proto::SpellEntry& spell, const uint32 type, const int32 basePoints, const uint32 targetA)
		{
			auto* effect = spell.add_effects();
			effect->set_index(spell.effects_size() - 1);
			effect->set_type(type);
			effect->set_basepoints(basePoints);
			effect->set_targeta(targetA);
			return *effect;
		}

		/// A damage spell of a family.
		proto::SpellEntry& AddBolt(const uint32 id = BoltId, const uint64 family = BoltFamily)
		{
			auto& spell = AddSpell(id, family);
			AddEffect(spell, spell_effects::SchoolDamage, BaseDamage, spell_effect_targets::TargetEnemy);
			return spell;
		}

		/// A "your next bolt ..." buff.
		proto::SpellEntry& AddBuff(const uint32 op, const uint32 auraType, const int32 value, const uint32 charges = 1)
		{
			auto& spell = AddSpell(BuffId, 0);
			spell.set_duration(10000);
			spell.set_proccharges(charges);
			// As the real buffs have it. The events of the hits must not use the charges.
			spell.set_procchance(100);
			spell.set_procflags(spell_proc_flags::DoneSpellMagicDmgClassNeg | spell_proc_flags::DoneSpellMagicDmgClassPos);
			auto& effect = AddEffect(spell, spell_effects::ApplyAura, value, spell_effect_targets::Caster);
			effect.set_aura(auraType);
			effect.set_miscvaluea(op);
			effect.set_affectmask(BoltFamily);
			return spell;
		}

		proto::SpellEntry& AddDamageBuff(const int32 percent = 50, const uint32 charges = 1)
		{
			return AddBuff(spell_mod_op::Damage, aura_type::AddPctModifier, percent, charges);
		}

		/// A channel that casts the sub spell at its target on every tick.
		void AddChannel(const uint32 subEffect = spell_effects::SchoolDamage)
		{
			auto& sub = AddSpell(SubSpellId, BoltFamily);
			AddEffect(sub, subEffect, BaseDamage, spell_effect_targets::TargetEnemy);

			auto& spell = AddSpell(BoltId, BoltFamily);
			spell.set_attributes(0, spell_attributes::Channeled);
			spell.set_duration(700);
			auto& effect = AddEffect(spell, spell_effects::ApplyAura, 0, spell_effect_targets::Caster);
			effect.set_aura(aura_type::PeriodicTriggerSpell);
			effect.set_amplitude(200);
			effect.set_triggerspell(SubSpellId);
			effect.set_targetb(spell_effect_targets::TargetEnemy);
		}

		SpellCastResult Cast(const uint32 spellId, const GameUnitS& at, const uint32 castTime = 0)
		{
			player->SetFacing(player->GetAngle(at));
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Unit);
			targetMap.SetUnitTarget(at.GetGuid());
			player->ResetCooldowns();
			return player->CastSpell(targetMap, *project.spells.getById(spellId), castTime, false, 0, true);
		}

		void Buff()
		{
			SpellTargetMap targetMap;
			targetMap.SetTargetMap(spell_cast_target_flags::Self);
			player->CastSpell(targetMap, *project.spells.getById(BuffId), 0, true, 0);
		}

		/// Damage the unit has taken since the last call.
		uint32 Taken(GameCreatureS& unit)
		{
			const uint32 taken = DummyHealth - unit.GetHealth();
			unit.Set<uint32>(object_fields::Health, DummyHealth);
			return taken;
		}

		static const AuraContainer* FindAura(const GameUnitS& unit, const uint32 spellId)
		{
			const AuraContainer* found = nullptr;
			unit.ForEachAura([&found, spellId](const AuraContainer& aura)
				{
					if (aura.GetSpellId() == spellId)
					{
						found = &aura;
					}
				});
			return found;
		}

		bool HasBuff() const { return FindAura(*player, BuffId) != nullptr; }

		void Wait(const uint32 milliseconds) { RunFor(std::chrono::milliseconds(milliseconds)); }

		/// Runs an action after a time, on the timers that casts and buffs use. Due timer events run in order of their time,
		/// but all of them in one go when the computer is late. So an action added before a longer cast sees the time before
		/// the end of the cast, which a look from outside of the timers may miss.
		void After(const uint32 milliseconds, std::function<void()> action)
		{
			player->GetTimers().AddEvent(std::move(action), GetAsyncTimeMs() + milliseconds);
		}

		/// Waits until the unit has been hit since the last call of Taken. A fixed wait may end with the due end of a cast
		/// still open when the process was not scheduled for a moment.
		bool WaitForHit(const GameCreatureS& unit)
		{
			return RunUntil([&unit] { return unit.GetHealth() < DummyHealth; });
		}

		/// Waits for the next hit and returns its damage alone: when the computer is late, several due ticks run in one go.
		uint32 NextHit(GameCreatureS& unit)
		{
			unit.Set<uint32>(object_fields::Health, DummyHealth);
			std::optional<uint32> hit;
			const scoped_connection recorder{ unit.damageTakenAmount.connect(
				[&hit](GameUnitS*, const uint32 amount, uint32) { hit = hit.value_or(amount); }) };
			REQUIRE(RunUntil([&hit] { return hit.has_value(); }));
			return *hit;
		}

		/// Waits until the unit has lost this much health since the last call of Taken.
		bool WaitForDamage(const GameCreatureS& unit, const uint32 damage)
		{
			return RunUntil([&unit, damage] { return unit.GetHealth() + damage <= DummyHealth; });
		}

		proto::UnitEntry* dummyUnit = nullptr;
		std::shared_ptr<GamePlayerS> player;
		std::shared_ptr<GameCreatureS> target;
	};
}

TEST_CASE_METHOD(ChargedModFixture, "A buff gained during a cast is left for the next one", "[charged_mods]")
{
	AddBolt();

	SECTION("cast time")
	{
		AddBuff(spell_mod_op::CastTime, aura_type::AddFlatModifier, -300);
		REQUIRE(Cast(BoltId, *target, 300) == spell_cast_result::CastOkay);
		Wait(100);
		Buff();
		REQUIRE(WaitForHit(*target));
		CHECK(Taken(*target) == BaseDamage);
		CHECK(HasBuff());

		// The next cast is instant
		REQUIRE(Cast(BoltId, *target, 300) == spell_cast_result::CastOkay);
		CHECK(Taken(*target) == BaseDamage);
		CHECK_FALSE(HasBuff());
	}

	SECTION("damage")
	{
		AddDamageBuff();
		REQUIRE(Cast(BoltId, *target, 300) == spell_cast_result::CastOkay);
		Wait(100);
		Buff();
		REQUIRE(WaitForHit(*target));
		CHECK(Taken(*target) == BaseDamage);
		CHECK(HasBuff());
	}
}

TEST_CASE_METHOD(ChargedModFixture, "A buff that runs out during the cast still counts", "[charged_mods]")
{
	AddBolt();
	AddDamageBuff().set_duration(150);
	Buff();
	// Between the end of the buff and the end of the cast
	bool looked = false;
	bool hadBuff = true;
	uint32 takenBefore = 0;
	After(250, [&]
		{
			looked = true;
			hadBuff = HasBuff();
			takenBefore = Taken(*target);
		});
	REQUIRE(Cast(BoltId, *target, 400) == spell_cast_result::CastOkay);
	REQUIRE(HasBuff());
	REQUIRE(RunUntil([&] { return looked; }));
	REQUIRE_FALSE(hadBuff);
	REQUIRE(takenBefore == 0);
	REQUIRE(WaitForHit(*target));
	CHECK(Taken(*target) == BaseDamage * 3 / 2);
}

TEST_CASE_METHOD(ChargedModFixture, "A cancelled cast uses no charge", "[charged_mods]")
{
	AddBolt();
	AddDamageBuff();
	Buff();
	REQUIRE(Cast(BoltId, *target, 300) == spell_cast_result::CastOkay);
	Wait(100);
	player->CancelCast(spell_interrupt_flags::Any);
	Wait(400);
	CHECK(Taken(*target) == 0);
	CHECK(HasBuff());

	REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
	CHECK(Taken(*target) == BaseDamage * 3 / 2);
	CHECK_FALSE(HasBuff());
}

TEST_CASE_METHOD(ChargedModFixture, "All targets and effects of a cast profit from one charge", "[charged_mods]")
{
	auto& spell = AddSpell(BoltId, BoltFamily);
	for (int i = 0; i < 2; ++i)
	{
		AddEffect(spell, spell_effects::SchoolDamage, BaseDamage, spell_effect_targets::NearbyEnemy).set_radius(10.0f);
	}
	AddDamageBuff(50, 2);
	const auto second = SpawnDummy(Vector3(-3.0f, 0.0f, 0.0f));
	Buff();

	for (int i = 0; i < 2; ++i)
	{
		REQUIRE(HasBuff());
		REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
		CHECK(Taken(*target) == BaseDamage * 3);
		CHECK(Taken(*second) == BaseDamage * 3);
	}
	CHECK_FALSE(HasBuff());
}

TEST_CASE_METHOD(ChargedModFixture, "Only the first of two projectiles in flight profits", "[charged_mods]")
{
	AddBolt().set_speed(20.0f);
	AddDamageBuff();
	const auto second = SpawnDummy(Vector3(-10.0f, 0.0f, 0.0f));
	const auto first = SpawnDummy(Vector3(10.0f, 0.0f, 0.0f));
	Buff();

	REQUIRE(Cast(BoltId, *first) == spell_cast_result::CastOkay);
	CHECK_FALSE(HasBuff());
	player->SetGlobalCooldown(0);
	REQUIRE(Cast(BoltId, *second) == spell_cast_result::CastOkay);
	REQUIRE(Taken(*first) == 0);
	// Gained while both fly: not used by them
	Buff();
	Wait(1000);
	CHECK(Taken(*first) == BaseDamage * 3 / 2);
	CHECK(Taken(*second) == BaseDamage);
	CHECK(HasBuff());
}

TEST_CASE_METHOD(ChargedModFixture, "All ticks of a channel profit from its charge", "[charged_mods]")
{
	AddChannel();
	AddDamageBuff();
	Buff();
	// For the next channel, before the first tick
	After(100, [&] { Buff(); });
	REQUIRE(Cast(BoltId, *target, 700) == spell_cast_result::CastOkay);
	CHECK_FALSE(HasBuff());
	REQUIRE(WaitForDamage(*target, 3 * BaseDamage * 3 / 2));
	CHECK(Taken(*target) == 3 * BaseDamage * 3 / 2);
	CHECK(HasBuff());
}

TEST_CASE_METHOD(ChargedModFixture, "A triggered sub spell profits from the charge of its cast", "[charged_mods]")
{
	AddBolt(SubSpellId);
	auto& spell = AddBolt();
	AddEffect(spell, spell_effects::TriggerSpell, 0, spell_effect_targets::TargetEnemy).set_triggerspell(SubSpellId);
	AddDamageBuff();
	Buff();
	REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
	Wait(100);
	CHECK(Taken(*target) == 2 * BaseDamage * 3 / 2);
	CHECK_FALSE(HasBuff());
}

TEST_CASE_METHOD(ChargedModFixture, "Stacks gained during the cast are left for the next one", "[charged_mods]")
{
	AddBolt();
	auto& buff = AddDamageBuff(10);
	buff.set_stackamount(5);
	buff.set_stack_reset_policy(1);
	buff.set_attributes(1, spell_attributes_b::ScaleWithStacks);
	Buff();
	Buff();
	Buff();
	REQUIRE(FindAura(*player, BuffId)->GetStackCount() == 3);

	REQUIRE(Cast(BoltId, *target, 300) == spell_cast_result::CastOkay);
	Wait(100);
	Buff();
	REQUIRE(WaitForHit(*target));
	CHECK(Taken(*target) == BaseDamage * 13 / 10);
	REQUIRE(HasBuff());
	CHECK(FindAura(*player, BuffId)->GetStackCount() == 1);
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, BoltId) == 10);
}

TEST_CASE_METHOD(ChargedModFixture, "Only casts the buff can help use its charge", "[charged_mods]")
{
	AddBolt();
	AddBolt(OtherId, OtherFamily);

	SECTION("spells of another family")
	{
		AddDamageBuff();
		Buff();
		REQUIRE(Cast(OtherId, *target) == spell_cast_result::CastOkay);
		CHECK(Taken(*target) == BaseDamage);
		CHECK(HasBuff());
	}

	SECTION("procs")
	{
		AddDamageBuff();
		Buff();
		SpellTargetMap targetMap;
		targetMap.SetTargetMap(spell_cast_target_flags::Unit);
		targetMap.SetUnitTarget(target->GetGuid());
		player->CastSpell(targetMap, *project.spells.getById(BoltId), 0, true, 0);
		CHECK(Taken(*target) == BaseDamage);
		CHECK(HasBuff());
	}

	SECTION("a cost modifier needs a cost")
	{
		AddBuff(spell_mod_op::Cost, aura_type::AddPctModifier, -100);
		Buff();
		REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
		CHECK(HasBuff());

		project.spells.getById(BoltId)->set_cost(50);
		player->SetGlobalCooldown(0);
		const uint32 mana = player->Get<uint32>(object_fields::Mana);
		REQUIRE(mana >= 50);
		REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
		CHECK_FALSE(HasBuff());
		CHECK(player->Get<uint32>(object_fields::Mana) >= mana);
	}

	SECTION("a cast time modifier needs a cast time")
	{
		AddBuff(spell_mod_op::CastTime, aura_type::AddFlatModifier, -300);
		Buff();
		REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
		CHECK(HasBuff());
	}
}

TEST_CASE_METHOD(ChargedModFixture, "Damage and crit modifiers need a cast that deals damage or heals", "[charged_mods]")
{
	const uint32 op = GENERATE(as<uint32>{}, spell_mod_op::Damage, spell_mod_op::CritChance, spell_mod_op::CritDamageBonus);
	AddBuff(op, aura_type::AddFlatModifier, 10);
	AddBolt(SubSpellId);
	auto& spell = AddSpell(BoltId, BoltFamily);
	spell.set_duration(5000);
	const auto addAura = [&spell](const uint32 auraType, const uint32 triggerSpell = 0)
	{
		auto& effect = AddEffect(spell, spell_effects::ApplyAura, 10, spell_effect_targets::Caster);
		effect.set_aura(auraType);
		effect.set_amplitude(4000);
		effect.set_triggerspell(triggerSpell);
		effect.set_targetb(spell_effect_targets::TargetEnemy);
	};
	bool helps = true;

	SECTION("mana over time")
	{
		addAura(aura_type::PeriodicEnergize);
		helps = false;
	}

	SECTION("a spell that repeats itself")
	{
		addAura(aura_type::PeriodicTriggerSpell, BoltId);
		helps = false;
	}

	SECTION("a proc is a cast of its own")
	{
		addAura(aura_type::ProcTriggerSpell, SubSpellId);
		helps = false;
	}

	SECTION("damage over time")
	{
		addAura(aura_type::PeriodicDamage);
	}

	SECTION("healing over time")
	{
		addAura(aura_type::PeriodicHeal);
	}

	SECTION("a sub spell")
	{
		AddEffect(spell, spell_effects::TriggerSpell, 0, spell_effect_targets::TargetEnemy).set_triggerspell(SubSpellId);
	}

	SECTION("ticks that cast a sub spell")
	{
		addAura(aura_type::PeriodicTriggerSpell, SubSpellId);
	}

	SECTION("a zone")
	{
		auto& effect = AddEffect(spell, spell_effects::PersistentAreaAura, 0, spell_effect_targets::TargetEnemy);
		effect.set_radius(8.0f);
		effect.set_amplitude(4000);
		effect.set_triggerspell(SubSpellId);
	}

	Buff();
	REQUIRE(HasBuff());
	REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
	CHECK(HasBuff() == !helps);
}

TEST_CASE_METHOD(ChargedModFixture, "A refreshed buff has all of its charges again", "[charged_mods]")
{
	AddBolt();
	AddDamageBuff(50, 2);
	const auto cast = [&](const uint32 castTime = 0)
	{
		player->SetGlobalCooldown(0);
		REQUIRE(Cast(BoltId, *target, castTime) == spell_cast_result::CastOkay);
		return Taken(*target);
	};
	Buff();

	SECTION("between two casts")
	{
		CHECK(cast() == BaseDamage * 3 / 2);
		REQUIRE(HasBuff());
		Buff();
	}

	SECTION("during a cast, which uses none of the new ones")
	{
		cast(300);
		Wait(100);
		Buff();
		REQUIRE(WaitForHit(*target));
		CHECK(Taken(*target) == BaseDamage * 3 / 2);
	}

	CHECK(cast() == BaseDamage * 3 / 2);
	CHECK(HasBuff());
	CHECK(cast() == BaseDamage * 3 / 2);
	CHECK_FALSE(HasBuff());
	CHECK(cast() == BaseDamage);
}

TEST_CASE_METHOD(ChargedModFixture, "A restored periodic effect leaves a charged buff alone", "[charged_mods]")
{
	auto& spell = AddSpell(BoltId, BoltFamily);
	spell.set_duration(10000);
	auto& effect = AddEffect(spell, spell_effects::ApplyAura, 100, spell_effect_targets::TargetAlly);
	effect.set_aura(aura_type::PeriodicHeal);
	effect.set_amplitude(300);
	AddDamageBuff();
	Buff();

	// On the healer itself, or on somebody else who enters the world of the healer
	const auto ally = SpawnPlayer(8);
	GamePlayerS& owner = GENERATE(false, true) ? *ally : *player;
	owner.Set<uint32>(object_fields::MaxHealth, 10000);
	PersistentAuraData data;
	data.spellId = BoltId;
	data.casterId = player->GetGuid();
	data.remainingDuration = 8000;
	data.effects.push_back({ 0, 100 });
	owner.RestorePersistentAuras({ data });
	REQUIRE(FindAura(owner, BoltId));

	owner.Set<uint32>(object_fields::Health, 1);
	REQUIRE(RunUntil([&] { return owner.GetHealth() > 50; }));
	CHECK(owner.GetHealth() - 1 == Approx(100).margin(3));
	CHECK(HasBuff());
	CHECK(player->GetTotalSpellMods(spell_mod_type::Pct, spell_mod_op::Damage, BoltId) == 50);
}

TEST_CASE_METHOD(ChargedModFixture, "A periodic trigger without its caster has no charged modifiers", "[charged_mods]")
{
	auto& sub = AddSpell(SubSpellId, BoltFamily);
	AddEffect(sub, spell_effects::Heal, 100, spell_effect_targets::Caster);
	auto& spell = AddSpell(BoltId, BoltFamily);
	spell.set_duration(10000);
	auto& effect = AddEffect(spell, spell_effects::ApplyAura, 0, spell_effect_targets::TargetAlly);
	effect.set_aura(aura_type::PeriodicTriggerSpell);
	effect.set_amplitude(300);
	effect.set_triggerspell(SubSpellId);
	effect.set_targetb(spell_effect_targets::Caster);
	AddDamageBuff();
	Buff();
	const auto ally = SpawnPlayer(8);
	ally->Set<uint32>(object_fields::MaxHealth, 10000);

	REQUIRE(Cast(BoltId, *ally) == spell_cast_result::CastOkay);
	REQUIRE_FALSE(HasBuff());
	REQUIRE(FindAura(*ally, BoltId));
	world->RemoveGameObject(*player);
	player.reset();

	// The unit that carries the effect casts the spell now
	ally->Set<uint32>(object_fields::Health, 1);
	REQUIRE(RunUntil([&] { return ally->GetHealth() > 50; }));
	CHECK(ally->GetHealth() - 1 == Approx(100).margin(3));
}

TEST_CASE_METHOD(ChargedModFixture, "Damage modifiers strengthen heals, bonus healing included", "[charged_mods]")
{
	auto& heal = AddSpell(BoltId, BoltFamily);
	AddEffect(heal, spell_effects::Heal, 100, spell_effect_targets::TargetAlly).set_powerbonusfactor(1.0f);
	AddDamageBuff();
	player->UpdateModifierValue(unit_mods::HealingDone, unit_mod_type::TotalValue, 100.0f, true);
	player->Set<uint32>(object_fields::MaxHealth, 10000);
	player->Set<uint32>(object_fields::Health, 1);

	Buff();
	REQUIRE(Cast(BoltId, *player) == spell_cast_result::CastOkay);
	CHECK(player->GetHealth() == 301);
	CHECK_FALSE(HasBuff());
}

TEST_CASE_METHOD(ChargedModFixture, "A refreshed periodic effect takes over the strength of the new cast", "[charged_mods]")
{
	const bool heals = GENERATE(false, true);
	auto& spell = AddSpell(BoltId, BoltFamily);
	spell.set_duration(10000);
	auto& effect = AddEffect(spell, spell_effects::ApplyAura, 100, heals ? spell_effect_targets::TargetAlly : spell_effect_targets::TargetEnemy);
	effect.set_aura(heals ? aura_type::PeriodicHeal : aura_type::PeriodicDamage);
	effect.set_amplitude(300);
	AddDamageBuff();
	player->Set<uint32>(object_fields::MaxHealth, 10000);

	const GameUnitS& on = heals ? static_cast<const GameUnitS&>(*player) : *target;
	const auto tick = [&]() -> uint32
	{
		player->Set<uint32>(object_fields::Health, 1);
		Taken(*target);
		uint32 amount = 0;
		REQUIRE(RunUntil([&]
			{
				amount = heals ? player->GetHealth() - 1 : DummyHealth - target->GetHealth();
				return amount >= 50;
			}));
		return amount;
	};

	REQUIRE(Cast(BoltId, on) == spell_cast_result::CastOkay);
	CHECK(tick() == Approx(100).margin(3));

	Buff();
	player->SetGlobalCooldown(0);
	REQUIRE(Cast(BoltId, on) == spell_cast_result::CastOkay);
	CHECK_FALSE(HasBuff());
	CHECK(tick() == Approx(150).margin(3));

	// And back again
	player->SetGlobalCooldown(0);
	REQUIRE(Cast(BoltId, on) == spell_cast_result::CastOkay);
	CHECK(tick() == Approx(100).margin(3));
}

TEST_CASE_METHOD(ChargedModFixture, "A refreshed periodic effect takes over the crit chance of the new cast", "[charged_mods]")
{
	auto& spell = AddSpell(BoltId, BoltFamily);
	spell.set_duration(10000);
	auto& effect = AddEffect(spell, spell_effects::ApplyAura, 100, spell_effect_targets::TargetEnemy);
	effect.set_aura(aura_type::PeriodicDamage);
	effect.set_amplitude(200);
	AddBuff(spell_mod_op::CritChance, aura_type::AddFlatModifier, 100);
	const uint32 crit = static_cast<uint32>(100.0f * player->GetCombatSettings().spell_crit_multiplier());
	REQUIRE(crit > 100);
	const auto tickAfterCast = [&]
	{
		player->SetGlobalCooldown(0);
		REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
		CHECK_FALSE(HasBuff());
		return NextHit(*target);
	};

	CHECK(tickAfterCast() == 100);
	Buff();
	CHECK(tickAfterCast() == crit);
	CHECK(tickAfterCast() == 100);
}

TEST_CASE_METHOD(ChargedModFixture, "Percentages on periodic damage are rounded", "[charged_mods][periodic_damage_done]")
{
	const uint32 base = GENERATE(15u, 18u);
	const uint32 atFive = base == 15 ? 16 : 19;
	const uint32 atTen = base == 15 ? 17 : 20;
	for (const uint32 id : { PeriodicBonusId, PeriodicBonusTwoId })
	{
		auto& bonus = AddSpell(id, 0);
		AddEffect(bonus, spell_effects::ApplyAura, id == PeriodicBonusId ? 5 : 10, spell_effect_targets::Caster)
			.set_aura(aura_type::ModPeriodicDamageDonePct);
	}

	uint32 castTime = 0;
	SECTION("aura")
	{
		auto& spell = AddSpell(BoltId, BoltFamily);
		spell.set_duration(5000);
		auto& effect = AddEffect(spell, spell_effects::ApplyAura, static_cast<int32>(base), spell_effect_targets::TargetEnemy);
		effect.set_aura(aura_type::PeriodicDamage);
		effect.set_amplitude(200);
	}

	SECTION("sub spells")
	{
		const uint32 subEffect = GENERATE(as<uint32>{}, spell_effects::SchoolDamage, spell_effects::HealthLeech);
		AddChannel(subEffect);
		project.spells.getById(SubSpellId)->mutable_effects(0)->set_basepoints(static_cast<int32>(base));
		auto& spell = *project.spells.getById(BoltId);
		spell.set_duration(5000);

		SECTION("channel")
		{
			castTime = 5000;
		}

		SECTION("periodic trigger")
		{
			spell.set_attributes(0, 0);
		}

		SECTION("zone")
		{
			spell.set_attributes(0, 0);
			auto& effect = *spell.mutable_effects(0);
			effect.set_type(spell_effects::PersistentAreaAura);
			effect.set_targeta(spell_effect_targets::TargetEnemy);
			effect.set_radius(8.0f);
		}
	}

	const auto tick = [&] { return NextHit(*target); };
	const auto apply = [&](const uint32 id)
	{
		SpellTargetMap self;
		self.SetTargetMap(spell_cast_target_flags::Self);
		player->CastSpell(self, *project.spells.getById(id), 0, true, 0);
	};

	REQUIRE(Cast(BoltId, *target, castTime) == spell_cast_result::CastOkay);
	CHECK(tick() == base);
	apply(PeriodicBonusId);
	CHECK(tick() == atFive);
	player->RemoveAllAurasFromCaster(player->GetGuid(), PeriodicBonusId);
	apply(PeriodicBonusTwoId);
	CHECK(tick() == atTen);
}

TEST_CASE_METHOD(ChargedModFixture, "ModPeriodicDamageDonePct works on running effects while it is active", "[charged_mods][periodic_damage_done]")
{
	auto& spell = AddSpell(PeriodicId, OtherFamily);
	spell.set_duration(10000);
	auto& effect = AddEffect(spell, spell_effects::ApplyAura, 100, spell_effect_targets::TargetEnemy);
	effect.set_aura(aura_type::PeriodicDamage);
	effect.set_amplitude(200);
	for (const uint32 id : { PeriodicBonusId, PeriodicBonusTwoId })
	{
		auto& bonus = AddSpell(id, 0);
		AddEffect(bonus, spell_effects::ApplyAura, id == PeriodicBonusId ? 10 : 20, spell_effect_targets::Caster).set_aura(54);
	}
	AddBolt();
	const auto apply = [&](const uint32 id)
	{
		SpellTargetMap self;
		self.SetTargetMap(spell_cast_target_flags::Self);
		player->CastSpell(self, *project.spells.getById(id), 0, true, 0);
	};
	const auto tick = [&] { return NextHit(*target); };

	REQUIRE(Cast(PeriodicId, *target) == spell_cast_result::CastOkay);
	CHECK(tick() == 100);
	apply(PeriodicBonusId);
	CHECK(tick() == 110);
	// Percentages add up
	apply(PeriodicBonusTwoId);
	CHECK(tick() == 130);
	player->RemoveAllAurasFromCaster(player->GetGuid(), PeriodicBonusId);
	CHECK(tick() == 120);

	SECTION("not on direct damage")
	{
		target->RemoveAllAurasFromCaster(player->GetGuid(), PeriodicId);
		Taken(*target);
		player->SetGlobalCooldown(0);
		REQUIRE(Cast(BoltId, *target) == spell_cast_result::CastOkay);
		CHECK(Taken(*target) == BaseDamage);
	}

	SECTION("not without the caster")
	{
		// A player, because a creature would evade without its enemy.
		const auto victim = SpawnPlayer(8);
		victim->Set<uint32>(object_fields::MaxHealth, DummyHealth);
		victim->Set<uint32>(object_fields::Health, DummyHealth);
		auto container = std::make_shared<AuraContainer>(*victim, player->GetGuid(), spell, 10000, 0);
		container->AddAuraEffect(spell.effects(0), 100);
		victim->ApplyAura(std::move(container));

		world->RemoveGameObject(*player);
		player.reset();
		REQUIRE(RunUntil([&] { return victim->GetHealth() < DummyHealth; }));
		CHECK(victim->GetHealth() == DummyHealth - 100);
	}
}

TEST_CASE_METHOD(ChargedModFixture, "ModPeriodicDamageDonePct counts the ticks of a channel", "[charged_mods][periodic_damage_done]")
{
	AddChannel(GENERATE(as<uint32>{}, spell_effects::SchoolDamage, spell_effects::HealthLeech));
	AddEffect(AddSpell(PeriodicBonusId, 0), spell_effects::ApplyAura, 10, spell_effect_targets::Caster).set_aura(54);
	SpellTargetMap self;
	self.SetTargetMap(spell_cast_target_flags::Self);
	REQUIRE(Cast(BoltId, *target, 700) == spell_cast_result::CastOkay);
	player->CastSpell(self, *project.spells.getById(PeriodicBonusId), 0, true, 0);
	REQUIRE(WaitForDamage(*target, 330));
	CHECK(Taken(*target) == 330);
}

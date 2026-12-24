// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Damage and healing over time can crit: every tick rolls on its own with the chance and multiplier
// a direct hit of the spell has. The caster's part is fixed when the effect is applied, the victim's
// part counts at each tick, and a critical tick is no crit for procs.

#include "catch.hpp"
#include "persistent_pet_fixture.h"

#include "game_server/spells/aura_container.h"
#include "game_server/spells/spell_effects.h"
#include "game_server/world/tile_subscriber.h"
#include "game_server/world/visibility_grid.h"
#include "game_server/world/visibility_tile.h"
#include "game/aura.h"
#include "game_protocol/game_incoming_packet.h"
#include "shared/proto_data/unit_classes.pb.h"

using namespace mmo;
using namespace mmo::pet_tests;

namespace
{
	constexpr uint32 PeriodicSpellId = 950;
	constexpr uint32 ProcPassiveSpellId = 951;
	constexpr uint32 ProcBuffSpellId = 952;

	constexpr uint32 SpellFamily = 0x4;
	constexpr uint32 Finesse = 6;

	/// One PeriodicAuraLog packet as a client reads it.
	struct TickLog
	{
		uint32 spellId = 0;
		uint32 auraType = 0;
		uint8 crit = 0;
		uint32 amount = 0;
	};

	/// A client that records the periodic ticks it is told about.
	struct TickWatcher final : TileSubscriber
	{
		explicit TickWatcher(GameUnitS& unit)
			: unit(unit)
		{
		}

		GameUnitS& GetGameUnit() const override { return unit; }
		void NotifyObjectsUpdated(const std::vector<GameObjectS*>&) override {}
		void NotifyObjectsSpawned(const std::vector<GameObjectS*>&, game::spawn_reason::Type) override {}
		void NotifyObjectsDespawned(const std::vector<GameObjectS*>&, game::despawn_reason::Type) override {}
		GameTime ClientToServerTime(const GameTime clientTimestamp) const override { return clientTimestamp; }
		GameTime ServerToClientTime(const GameTime serverTimestamp) const override { return serverTimestamp; }
		bool HasReceivedTimeSyncResponse() const override { return true; }
		bool IsObjectKnown(uint64) const override { return true; }

		void SendPacket(game::Protocol::OutgoingPacket&, const std::vector<char>& buffer, bool) override
		{
			io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
			game::IncomingPacket packet;
			REQUIRE(game::IncomingPacket::Start(packet, source) == receive_state::Complete);
			if (packet.GetId() != game::realm_client_packet::PeriodicAuraLog)
			{
				return;
			}

			uint64 targetGuid = 0, casterGuid = 0;
			TickLog tick;
			REQUIRE((packet >> io::read_packed_guid(targetGuid) >> io::read_packed_guid(casterGuid)
				>> io::read<uint32>(tick.spellId) >> io::read<uint32>(tick.auraType)
				>> io::read<uint8>(tick.crit) >> io::read<uint32>(tick.amount)));
			ticks.push_back(tick);
		}

		GameUnitS& unit;
		std::vector<TickLog> ticks;
	};

	struct PeriodicCritFixture : PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> caster;
		std::shared_ptr<GamePlayerS> observer;
		std::shared_ptr<GameCreatureS> enemy;
		std::unique_ptr<TickWatcher> tickWatcher;

		PeriodicCritFixture()
		{
			project.combatSettings.set_spell_crit_multiplier(1.5f);
			project.combatSettings.set_spell_weapon_crit_multiplier(2.0f);
			SetCritChance(0.0f, 0.0f);

			caster = SpawnPlayer();
			observer = SpawnPlayer();
			observer->Set<uint32>(object_fields::MaxHealth, 1000);
			observer->Set<uint32>(object_fields::Health, 500);
			enemy = SpawnCreature(*rockUnit);
			enemy->Set<uint32>(object_fields::MaxHealth, 1000);
			enemy->Set<uint32>(object_fields::Health, 1000);

			tickWatcher = std::make_unique<TickWatcher>(*observer);
			ObserverTile().GetWatchers().add(tickWatcher.get());
		}

		~PeriodicCritFixture()
		{
			RunQueuedWork();
			ObserverTile().GetWatchers().remove(tickWatcher.get());
		}

		VisibilityTile& ObserverTile() const
		{
			TileIndex2D index;
			world->GetGrid().GetTilePosition(observer->GetPosition(), index[0], index[1]);
			return world->GetGrid().RequireTile(index);
		}

		void SetCritChance(const float spell, const float technique)
		{
			project.combatSettings.set_spell_default_crit_chance(spell);
			project.combatSettings.set_spell_weapon_default_crit_chance(technique);
		}

		proto::SpellEntry& AddAuraSpell(const uint32 id, const aura_type::Type aura, const int32 basePoints)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Test Spell");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_rank(1);
			spell->set_baseid(id);
			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(static_cast<uint32>(aura));
			effect->set_basepoints(basePoints);
			effect->set_targeta(spell_effect_targets::Caster);
			return *spell;
		}

		/// A spell whose aura ticks once for 10, shortly after it is applied.
		proto::SpellEntry& AddPeriodicSpell(const aura_type::Type aura, const SpellDmgClass dmgClass = spell_dmg_class::Magic)
		{
			proto::SpellEntry& spell = AddAuraSpell(PeriodicSpellId, aura, 10);
			spell.set_familyflags(SpellFamily);
			spell.set_dmgclass(dmgClass);
			spell.mutable_effects(0)->set_amplitude(20);
			return spell;
		}

		static void Apply(GameUnitS& victim, const GameUnitS& from, const proto::SpellEntry& spell, const GameTime duration)
		{
			auto container = std::make_shared<AuraContainer>(victim, from.GetGuid(), spell, duration, /*itemGuid=*/0);
			container->AddAuraEffect(spell.effects(0), spell.effects(0).basepoints());
			victim.ApplyAura(std::move(container));
		}

		/// Applies the periodic spell; its only tick comes once the io service runs.
		static void ApplyPeriodic(GameUnitS& victim, const GameUnitS& from, const proto::SpellEntry& spell)
		{
			Apply(victim, from, spell, spell.effects(0).amplitude());
		}

		TickLog WaitForTick()
		{
			REQUIRE(RunUntil([this] { return !tickWatcher->ticks.empty(); }));
			RunFor(std::chrono::milliseconds(50));
			REQUIRE(tickWatcher->ticks.size() == 1);
			return tickWatcher->ticks.front();
		}

		/// Ticks the spell once on the enemy and checks what lands, what is logged and how.
		void CheckDamageTick(const GameUnitS& from, const proto::SpellEntry& spell, const uint32 expected, const bool expectCrit)
		{
			ApplyPeriodic(*enemy, from, spell);
			CheckPendingDamageTick(expected, expectCrit);
		}

		void CheckPendingDamageTick(const uint32 expected, const bool expectCrit)
		{
			uint32 dealt = 0;
			const scoped_connection damageRecorder{ enemy->damageTakenAmount.connect(
				[&dealt](GameUnitS*, const uint32 amount, uint32) { dealt += amount; }) };

			const TickLog tick = WaitForTick();
			CHECK(dealt == expected);
			CHECK(tick.spellId == PeriodicSpellId);
			CHECK(tick.auraType == aura_type::PeriodicDamage);
			CHECK(tick.amount == expected);
			CHECK(tick.crit == (expectCrit ? 1 : 0));
		}
	};
}

TEST_CASE_METHOD(PeriodicCritFixture, "The crit profile follows the damage class and heals use spell crit", "[periodic_crit]")
{
	SetCritChance(7.0f, 11.0f);
	caster->ModifyMeleeCritChanceBonus(4.0f, true);
	proto::SpellEntry& spell = AddPeriodicSpell(aura_type::PeriodicDamage);

	for (const auto dmgClass : { spell_dmg_class::None, spell_dmg_class::Magic })
	{
		spell.set_dmgclass(dmgClass);
		const SpellCritProfile profile = SpellEffects::GetSpellCritProfile(*caster, spell, false);
		CHECK(profile.chance == Approx(7.0f));
		CHECK(profile.multiplier == Approx(1.5f));
	}

	for (const auto dmgClass : { spell_dmg_class::Melee, spell_dmg_class::Ranged })
	{
		spell.set_dmgclass(dmgClass);
		const SpellCritProfile damage = SpellEffects::GetSpellCritProfile(*caster, spell, false);
		CHECK(damage.chance == Approx(15.0f));
		CHECK(damage.multiplier == Approx(2.0f));

		const SpellCritProfile heal = SpellEffects::GetSpellCritProfile(*caster, spell, true);
		CHECK(heal.chance == Approx(7.0f));
		CHECK(heal.multiplier == Approx(2.0f));
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "A tick of a spell crits with the spell crit multiplier", "[periodic_crit]")
{
	SetCritChance(100.0f, 0.0f);
	CheckDamageTick(*caster, AddPeriodicSpell(aura_type::PeriodicDamage), 15, true);
}

TEST_CASE_METHOD(PeriodicCritFixture, "A tick of a melee or ranged spell crits like a weapon technique", "[periodic_crit]")
{
	SetCritChance(0.0f, 100.0f);
	const auto dmgClass = GENERATE(spell_dmg_class::Melee, spell_dmg_class::Ranged);
	CheckDamageTick(*caster, AddPeriodicSpell(aura_type::PeriodicDamage, dmgClass), 20, true);
}

TEST_CASE_METHOD(PeriodicCritFixture, "A healing tick crits for double with the spell crit chance", "[periodic_crit]")
{
	SetCritChance(100.0f, 0.0f);
	const auto dmgClass = GENERATE(spell_dmg_class::Magic, spell_dmg_class::Melee);

	uint32 healed = 0;
	const scoped_connection healRecorder{ observer->healedAmount.connect(
		[&healed](GameUnitS*, const uint32 amount) { healed += amount; }) };
	ApplyPeriodic(*observer, *caster, AddPeriodicSpell(aura_type::PeriodicHeal, dmgClass));

	const TickLog tick = WaitForTick();
	CHECK(healed == 20);
	CHECK(tick.auraType == aura_type::PeriodicHeal);
	CHECK(tick.amount == 20);
	CHECK(tick.crit == 1);
}

TEST_CASE_METHOD(PeriodicCritFixture, "Ticks without crit chance stay normal", "[periodic_crit]")
{
	SECTION("Damage")
	{
		CheckDamageTick(*caster, AddPeriodicSpell(aura_type::PeriodicDamage), 10, false);
	}

	SECTION("Healing")
	{
		ApplyPeriodic(*observer, *caster, AddPeriodicSpell(aura_type::PeriodicHeal));
		const TickLog tick = WaitForTick();
		CHECK(tick.amount == 10);
		CHECK(tick.crit == 0);
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "A tick without damage or healing is no crit", "[periodic_crit]")
{
	SetCritChance(100.0f, 100.0f);

	SECTION("Damage")
	{
		proto::SpellEntry& spell = AddPeriodicSpell(aura_type::PeriodicDamage);
		spell.mutable_effects(0)->set_basepoints(0);
		CheckDamageTick(*caster, spell, 0, false);
	}

	SECTION("Healing")
	{
		proto::SpellEntry& spell = AddPeriodicSpell(aura_type::PeriodicHeal);
		spell.mutable_effects(0)->set_basepoints(0);
		ApplyPeriodic(*observer, *caster, spell);
		const TickLog tick = WaitForTick();
		CHECK(tick.amount == 0);
		CHECK(tick.crit == 0);
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "An energizing tick never crits", "[periodic_crit]")
{
	SetCritChance(100.0f, 100.0f);
	observer->Set<uint32>(object_fields::MaxMana, 1000);
	observer->Set<uint32>(object_fields::Mana, 100);
	ApplyPeriodic(*observer, *caster, AddPeriodicSpell(aura_type::PeriodicEnergize));

	const TickLog tick = WaitForTick();
	CHECK(tick.auraType == aura_type::PeriodicEnergize);
	CHECK(tick.amount == 10);
	CHECK(tick.crit == 0);
}

TEST_CASE_METHOD(PeriodicCritFixture, "The victim's chance to be crit counts at each tick", "[periodic_crit]")
{
	SECTION("A reduction prevents the crit")
	{
		SetCritChance(100.0f, 0.0f);
		ApplyPeriodic(*enemy, *caster, AddPeriodicSpell(aura_type::PeriodicDamage));
		enemy->ModifyCritChanceTakenBonus(-100.0f, true);
		CheckPendingDamageTick(10, false);
	}

	SECTION("A vulnerability causes it")
	{
		ApplyPeriodic(*enemy, *caster, AddPeriodicSpell(aura_type::PeriodicDamage));
		enemy->ModifyCritChanceTakenBonus(100.0f, true);
		CheckPendingDamageTick(15, true);
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "The caster's crit chance and talents are fixed when the effect is applied", "[periodic_crit]")
{
	SpellModifier chance{};
	chance.op = spell_mod_op::CritChance;
	chance.type = spell_mod_type::Flat;
	chance.value = 100;
	chance.mask = SpellFamily;
	SpellModifier bonus = chance;
	bonus.op = spell_mod_op::CritDamageBonus;
	bonus.type = spell_mod_type::Pct;
	const proto::SpellEntry& spell = AddPeriodicSpell(aura_type::PeriodicDamage);

	SECTION("Talents present at that time count until the end")
	{
		caster->ModifySpellMod(chance, true);
		caster->ModifySpellMod(bonus, true);
		ApplyPeriodic(*enemy, *caster, spell);
		caster->ModifySpellMod(chance, false);
		caster->ModifySpellMod(bonus, false);

		// 1.5x with a +100% bonus part is 2x.
		CheckPendingDamageTick(20, true);
	}

	SECTION("Later ones do not")
	{
		ApplyPeriodic(*enemy, *caster, spell);
		caster->ModifySpellMod(chance, true);
		CheckPendingDamageTick(10, false);
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "An effect whose caster is gone still crits", "[periodic_crit]")
{
	// Let the enemy notice the players before one leaves. The observer keeps it in combat: an enemy
	// without anybody left to fight evades and drops the effects of others.
	io.poll();
	enemy->threatened(*observer, 1.0f);

	SetCritChance(100.0f, 0.0f);
	ApplyPeriodic(*enemy, *caster, AddPeriodicSpell(aura_type::PeriodicDamage));

	SECTION("Left the world")
	{
		const std::weak_ptr<GamePlayerS> weakCaster = caster;
		world->RemoveGameObject(*caster);
		caster.reset();
		REQUIRE(weakCaster.expired());
		CheckPendingDamageTick(15, true);
	}

	SECTION("Died")
	{
		caster->Kill(nullptr);
		REQUIRE_FALSE(caster->IsAlive());
		CheckPendingDamageTick(15, true);
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "A critical tick is no crit for procs", "[periodic_crit]")
{
	SetCritChance(100.0f, 0.0f);
	AddAuraSpell(ProcBuffSpellId, aura_type::ModStat, 1).set_duration(60000);
	proto::SpellEntry& passive = AddAuraSpell(ProcPassiveSpellId, aura_type::ProcTriggerSpell, 0);
	passive.mutable_effects(0)->set_triggerspell(ProcBuffSpellId);
	passive.set_procflags(spell_proc_flags::DonePeriodicDamage);
	passive.set_procchance(100);

	const auto hasBuff = [this] { return caster->HasAuraSpellFromCaster(ProcBuffSpellId, caster->GetGuid()); };

	SECTION("A proc on critical hits does not fire")
	{
		passive.set_procexflags(proc_ex_flags::CriticalHit);
		Apply(*caster, *caster, passive, 0);
		CheckDamageTick(*caster, AddPeriodicSpell(aura_type::PeriodicDamage), 15, true);
		CHECK_FALSE(hasBuff());
	}

	SECTION("A proc on any tick does")
	{
		Apply(*caster, *caster, passive, 0);
		CheckDamageTick(*caster, AddPeriodicSpell(aura_type::PeriodicDamage), 15, true);
		CHECK(hasBuff());
	}
}

TEST_CASE_METHOD(PeriodicCritFixture, "A creature's ticks crit with the base chance", "[periodic_crit]")
{
	// 150 Finesse above neutral would be 100 % melee crit from attributes.
	auto* unitClass = project.unitClasses.add(1);
	unitClass->set_name("Test");
	unitClass->set_internalname("test");
	unitClass->set_powertype(proto::StatConstants_PowerType_MANA);
	auto* values = unitClass->add_levelbasevalues();
	values->set_health(100);
	values->set_mana(100);
	auto* source = unitClass->add_meleecritsources();
	source->set_attribute(Finesse);
	source->set_pointsper(1.5f);
	source->set_above(20.0f);
	impUnit->set_unitclassid(1);
	impUnit->set_usestatbasedsystem(true);

	const auto creature = SpawnCreature(*impUnit);
	creature->UpdateModifierValue(GameUnitS::GetUnitModByStat(Finesse), unit_mod_type::TotalValue, 170.0f, true);
	REQUIRE(static_cast<const GameUnitS&>(*creature).GetMeleeCritChanceFromAttributes() == Approx(100.0f));

	SECTION("Spell")
	{
		SetCritChance(100.0f, 0.0f);
		CheckDamageTick(*creature, AddPeriodicSpell(aura_type::PeriodicDamage), 15, true);
	}

	SECTION("Bleed")
	{
		SetCritChance(0.0f, 100.0f);
		CheckDamageTick(*creature, AddPeriodicSpell(aura_type::PeriodicDamage, spell_dmg_class::Melee), 20, true);
	}

	SECTION("Bleed without the attribute part")
	{
		CheckDamageTick(*creature, AddPeriodicSpell(aura_type::PeriodicDamage, spell_dmg_class::Melee), 10, false);
	}
}

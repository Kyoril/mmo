// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The auras and the spell effect the attribute stage bonuses are built from: ModHealingDonePct,
// ModCritDamageBonus, ModMaxHealthPct, ModRageGenerationPct and EnergizePct. How the crit damage and
// rage auras join the bonuses from attributes is covered in attribute_sources_test.cpp.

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
	constexpr uint32 BonusSpellId = 960;
	constexpr uint32 OtherBonusSpellId = 961;
	constexpr uint32 FlatHealingSpellId = 962;
	constexpr uint32 ActionSpellId = 963;
	constexpr uint32 PetTalentId = 964;

	/// One amount a client is told about: a heal, a tick or an energize.
	struct AmountLog
	{
		uint64 target = 0;
		uint64 caster = 0;
		uint32 spellId = 0;
		/// Power type of an energize; 0 otherwise.
		uint32 powerType = 0;
		uint32 amount = 0;
	};

	/// A client that records the heals, ticks and energizes it is told about.
	struct AmountWatcher final : TileSubscriber
	{
		explicit AmountWatcher(GameUnitS& unit)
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

			AmountLog log;
			switch (packet.GetId())
			{
			case game::realm_client_packet::SpellHealLog:
				REQUIRE((packet >> io::read_packed_guid(log.target) >> io::read_packed_guid(log.caster)
					>> io::read<uint32>(log.spellId) >> io::read<uint32>(log.amount)));
				heals.push_back(log);
				break;

			case game::realm_client_packet::PeriodicAuraLog:
			{
				uint32 auraType = 0;
				uint8 crit = 0;
				REQUIRE((packet >> io::read_packed_guid(log.target) >> io::read_packed_guid(log.caster)
					>> io::read<uint32>(log.spellId) >> io::read<uint32>(auraType)
					>> io::read<uint8>(crit) >> io::read<uint32>(log.amount)));
				ticks.push_back(log);
				break;
			}

			case game::realm_client_packet::SpellEnergizeLog:
				REQUIRE((packet >> io::read_packed_guid(log.target) >> io::read_packed_guid(log.caster)
					>> io::read<uint32>(log.spellId) >> io::read<uint32>(log.powerType) >> io::read<uint32>(log.amount)));
				energizes.push_back(log);
				break;

			default:
				break;
			}
		}

		GameUnitS& unit;
		std::vector<AmountLog> heals;
		std::vector<AmountLog> ticks;
		std::vector<AmountLog> energizes;
	};

	struct StageEffectFixture : PersistentPetFixture
	{
		std::shared_ptr<GamePlayerS> caster;
		std::shared_ptr<GamePlayerS> target;
		std::unique_ptr<AmountWatcher> clientWatcher;

		StageEffectFixture()
		{
			project.combatSettings.set_spell_crit_multiplier(1.5f);
			project.combatSettings.set_spell_weapon_crit_multiplier(2.0f);
			SetCritChance(0.0f);

			for (auto& levelValues : *mainClass->mutable_levelbasevalues())
			{
				levelValues.set_health(200);
			}

			caster = SpawnPlayer();
			target = SpawnPlayer();

			clientWatcher = std::make_unique<AmountWatcher>(*target);
			TargetTile().GetWatchers().add(clientWatcher.get());
		}

		~StageEffectFixture()
		{
			RunQueuedWork();
			TargetTile().GetWatchers().remove(clientWatcher.get());
		}

		VisibilityTile& TargetTile() const
		{
			TileIndex2D index;
			world->GetGrid().GetTilePosition(target->GetPosition(), index[0], index[1]);
			return world->GetGrid().RequireTile(index);
		}

		void SetCritChance(const float chance)
		{
			project.combatSettings.set_spell_default_crit_chance(chance);
			project.combatSettings.set_spell_weapon_default_crit_chance(chance);
		}

		/// Adds a spell with a single effect of the given amount.
		proto::SpellEntry& AddEffectSpell(const uint32 id, const spell_effects::Type type, const int32 basePoints)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Test Spell");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_rank(1);
			spell->set_baseid(id);
			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(type);
			effect->set_basepoints(basePoints);
			effect->set_targeta(spell_effect_targets::TargetAny);
			return *spell;
		}

		proto::SpellEntry& AddAuraSpell(const uint32 id, const aura_type::Type aura, const int32 basePoints)
		{
			proto::SpellEntry& spell = AddEffectSpell(id, spell_effects::ApplyAura, basePoints);
			spell.mutable_effects(0)->set_aura(static_cast<uint32>(aura));
			return spell;
		}

		static void Apply(GameUnitS& owner, const GameUnitS& from, const proto::SpellEntry& spell, const GameTime duration = 0)
		{
			auto container = std::make_shared<AuraContainer>(owner, from.GetGuid(), spell, duration, /*itemGuid=*/0);
			container->AddAuraEffect(spell.effects(0), spell.effects(0).basepoints());
			owner.ApplyAura(std::move(container));
		}

		/// Puts an aura of the given type and amount on a unit, cast by itself.
		void ApplyBonus(GameUnitS& owner, const aura_type::Type aura, const int32 basePoints, const uint32 id = BonusSpellId)
		{
			Apply(owner, owner, AddAuraSpell(id, aura, basePoints));
		}

		static void RemoveBonus(GameUnitS& owner, const uint32 id = BonusSpellId)
		{
			REQUIRE(owner.RemoveAuraBySpellId(id, owner.GetGuid()));
		}

		void MakeWounded() const
		{
			target->Set<uint32>(object_fields::MaxHealth, 10000);
			target->Set<uint32>(object_fields::Health, 1000);
		}

		/// Casts the action spell, a direct heal, at the wounded target.
		/// @returns The health it restored, which the client was told as well.
		uint32 CastHeal()
		{
			MakeWounded();
			clientWatcher->heals.clear();
			REQUIRE(CastAt(*caster, ActionSpellId, target.get()) == spell_cast_result::CastOkay);
			REQUIRE(RunUntil([this] { return !clientWatcher->heals.empty(); }));

			const uint32 healed = target->GetHealth() - 1000;
			CHECK(clientWatcher->heals.front().amount == healed);
			return healed;
		}

		/// Waits for the only tick of the action spell.
		/// @returns The amount the client was told.
		uint32 WaitForTick()
		{
			REQUIRE(RunUntil([this] { return !clientWatcher->ticks.empty(); }));
			RunFor(std::chrono::milliseconds(50));
			REQUIRE(clientWatcher->ticks.size() == 1);
			return clientWatcher->ticks.front().amount;
		}

		/// Casts the action spell, an energize, at the target.
		void CastEnergize()
		{
			REQUIRE(CastAt(*caster, ActionSpellId, target.get()) == spell_cast_result::CastOkay);
			RunFor(std::chrono::milliseconds(30));
		}

		void SetMana(const int32 mana, const uint32 maxMana) const
		{
			target->Set<uint32>(object_fields::MaxMana, maxMana);
			target->Set<int32>(object_fields::Mana, mana);
		}
	};
}

TEST_CASE_METHOD(StageEffectFixture, "ModHealingDonePct raises direct heals", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::Heal, 100);
	CHECK(CastHeal() == 100);

	ApplyBonus(*caster, aura_type::ModHealingDonePct, 3);
	CHECK(CastHeal() == 103);

	// Several auras add their percentages: 20 % and not 20.51 %.
	ApplyBonus(*caster, aura_type::ModHealingDonePct, 17, OtherBonusSpellId);
	CHECK(CastHeal() == 120);

	RemoveBonus(*caster);
	RemoveBonus(*caster, OtherBonusSpellId);
	CHECK(CastHeal() == 100);
}

TEST_CASE_METHOD(StageEffectFixture, "ModHealingDonePct counts once on the bonus healing of a direct heal", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::Heal, 100).mutable_effects(0)->set_powerbonusfactor(0.5f);
	ApplyBonus(*caster, aura_type::ModHealingDone, 100, FlatHealingSpellId);
	CHECK(CastHeal() == 150);

	// (100 + 0.5 x 100) x 1.2
	ApplyBonus(*caster, aura_type::ModHealingDonePct, 20);
	CHECK(CastHeal() == 180);

	SetCritChance(100.0f);
	CHECK(CastHeal() == 360);
}

TEST_CASE_METHOD(StageEffectFixture, "ModHealingDonePct of the target does nothing for heals it receives", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::Heal, 100);
	ApplyBonus(*target, aura_type::ModHealingDonePct, 20);
	CHECK(CastHeal() == 100);
}

TEST_CASE_METHOD(StageEffectFixture, "ModHealingDonePct never turns a heal negative", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::Heal, 100);
	ApplyBonus(*caster, aura_type::ModHealingDonePct, -150);
	CHECK(CastHeal() == 0);
}

TEST_CASE_METHOD(StageEffectFixture, "ModHealingDonePct raises healing ticks as fixed when the effect was applied", "[stage_effects]")
{
	proto::SpellEntry& spell = AddAuraSpell(ActionSpellId, aura_type::PeriodicHeal, 100);
	spell.mutable_effects(0)->set_amplitude(20);
	MakeWounded();

	uint32 expected = 103;
	SECTION("The rolled amount alone")
	{
		ApplyBonus(*caster, aura_type::ModHealingDonePct, 3);
	}

	SECTION("Together with the bonus healing, once")
	{
		spell.mutable_effects(0)->set_powerbonusfactor(0.5f);
		ApplyBonus(*caster, aura_type::ModHealingDone, 100, FlatHealingSpellId);
		ApplyBonus(*caster, aura_type::ModHealingDonePct, 20);
		expected = 180;
	}

	Apply(*target, *caster, spell, 20);
	RemoveBonus(*caster);
	CHECK(WaitForTick() == expected);
	CHECK(target->GetHealth() == 1000 + expected);
}

TEST_CASE_METHOD(StageEffectFixture, "ModCritDamageBonus adds percentage points to every crit multiplier", "[stage_effects]")
{
	proto::SpellEntry& spell = AddEffectSpell(ActionSpellId, spell_effects::SchoolDamage, 100);
	const auto multiplier = [&spell](const GameUnitS& unit, const SpellDmgClass dmgClass, const bool isHeal)
	{
		spell.set_dmgclass(dmgClass);
		return SpellEffects::GetSpellCritProfile(unit, spell, isHeal).multiplier;
	};

	ApplyBonus(*caster, aura_type::ModCritDamageBonus, 10);
	CHECK(multiplier(*caster, spell_dmg_class::Magic, false) == Approx(1.6f));
	CHECK(multiplier(*caster, spell_dmg_class::Melee, false) == Approx(2.1f));
	CHECK(multiplier(*caster, spell_dmg_class::Magic, true) == Approx(2.1f));

	ApplyBonus(*caster, aura_type::ModCritDamageBonus, 5, OtherBonusSpellId);
	CHECK(multiplier(*caster, spell_dmg_class::Magic, false) == Approx(1.65f));

	RemoveBonus(*caster);
	RemoveBonus(*caster, OtherBonusSpellId);
	CHECK(multiplier(*caster, spell_dmg_class::Magic, false) == Approx(1.5f));

	const auto creature = SpawnCreature(*rockUnit);
	Apply(*creature, *creature, *project.spells.getById(BonusSpellId));
	CHECK(multiplier(*creature, spell_dmg_class::Magic, false) == Approx(1.6f));
}

TEST_CASE_METHOD(StageEffectFixture, "ModCritDamageBonus raises critical ticks as fixed when the effect was applied", "[stage_effects]")
{
	SetCritChance(100.0f);
	MakeWounded();

	// 25 gives multipliers a float holds exactly, so the truncated amounts are exact as well.
	ApplyBonus(*caster, aura_type::ModCritDamageBonus, 25);

	const auto aura = GENERATE(aura_type::PeriodicDamage, aura_type::PeriodicHeal);
	proto::SpellEntry& spell = AddAuraSpell(ActionSpellId, aura, 100);
	spell.mutable_effects(0)->set_amplitude(20);
	Apply(*target, *caster, spell, 20);
	RemoveBonus(*caster);
	CHECK(WaitForTick() == (aura == aura_type::PeriodicDamage ? 175 : 225));
}

TEST_CASE_METHOD(StageEffectFixture, "ModMaxHealthPct raises a player's maximum health and leaves its health alone", "[stage_effects]")
{
	REQUIRE(target->GetMaxHealth() == 200);
	REQUIRE(target->GetHealth() == 200);

	ApplyBonus(*target, aura_type::ModMaxHealthPct, 5);
	CHECK(target->GetMaxHealth() == 210);
	CHECK(target->GetHealth() == 200);

	// Several auras add their percentages: 20 % and not 20.75 %.
	ApplyBonus(*target, aura_type::ModMaxHealthPct, 15, OtherBonusSpellId);
	CHECK(target->GetMaxHealth() == 240);
	RemoveBonus(*target, OtherBonusSpellId);
	CHECK(target->GetMaxHealth() == 210);

	SECTION("Removing it at full health caps the health")
	{
		target->Set<uint32>(object_fields::Health, 210);
		RemoveBonus(*target);
		CHECK(target->GetMaxHealth() == 200);
		CHECK(target->GetHealth() == 200);
	}

	SECTION("Removing it keeps lower health")
	{
		target->Set<uint32>(object_fields::Health, 150);
		RemoveBonus(*target);
		CHECK(target->GetMaxHealth() == 200);
		CHECK(target->GetHealth() == 150);
	}
}

TEST_CASE_METHOD(StageEffectFixture, "ModMaxHealthPct counts after the health from attributes", "[stage_effects]")
{
	constexpr uint32 Attribute = 7;
	auto* source = mainClass->add_healthstatsources();
	source->set_statid(Attribute);
	source->set_factor(1.0f);
	target->UpdateModifierValue(GameUnitS::GetUnitModByStat(Attribute), unit_mod_type::TotalValue, 100.0f, true);
	REQUIRE(target->GetMaxHealth() == 300);

	ApplyBonus(*target, aura_type::ModMaxHealthPct, 5);
	CHECK(target->GetMaxHealth() == 315);
}

TEST_CASE_METHOD(StageEffectFixture, "Another stack of ModMaxHealthPct does not cost health", "[stage_effects]")
{
	proto::SpellEntry& spell = AddAuraSpell(BonusSpellId, aura_type::ModMaxHealthPct, 5);
	spell.set_attributes(1, spell_attributes_b::ScaleWithStacks);
	spell.set_stackamount(2);
	spell.set_stack_reset_policy(1);

	Apply(*target, *target, spell);
	target->Set<uint32>(object_fields::Health, 210);
	Apply(*target, *target, spell);
	CHECK(target->GetMaxHealth() == 220);
	CHECK(target->GetHealth() == 210);
}

TEST_CASE_METHOD(StageEffectFixture, "ModMaxHealthPct raises a creature's maximum health", "[stage_effects]")
{
	uint32 baseHealth = 100;

	SECTION("With health from its entry")
	{
	}

	SECTION("With health from the stat formula and the elite multiplier")
	{
		auto* unitClass = project.unitClasses.add(1);
		unitClass->set_name("Test Class");
		unitClass->set_internalname("test_class");
		unitClass->set_powertype(proto::StatConstants_PowerType_MANA);
		unitClass->set_basemeleeattacktime(2000);
		for (uint32 level = 0; level < 2; ++level)
		{
			auto* values = unitClass->add_levelbasevalues();
			values->set_health(100);
			values->set_mana(0);
		}
		rockUnit->set_unitclassid(1);
		rockUnit->set_usestatbasedsystem(true);
		rockUnit->set_elitestatmultiplier(3.0f);
		baseHealth = 300;
	}

	const auto creature = SpawnCreature(*rockUnit);
	REQUIRE(creature->GetMaxHealth() == baseHealth);
	creature->Set<uint32>(object_fields::Health, baseHealth);

	ApplyBonus(*creature, aura_type::ModMaxHealthPct, 5);
	CHECK(creature->GetMaxHealth() == baseHealth * 105 / 100);
	CHECK(creature->GetHealth() == baseHealth);

	// Every refresh starts from the unmodified value again.
	creature->RefreshStats();
	CHECK(creature->GetMaxHealth() == baseHealth * 105 / 100);

	creature->Set<uint32>(object_fields::Health, creature->GetMaxHealth());
	RemoveBonus(*creature);
	CHECK(creature->GetMaxHealth() == baseHealth);
	CHECK(creature->GetHealth() == baseHealth);
}

TEST_CASE_METHOD(StageEffectFixture, "ModMaxHealthPct on a pet multiplies with the pet entry and the owner's bonus", "[stage_effects]")
{
	caster->SetStoredPets({ MakeStoredPet(ImpPetId) });
	GameCreatureS* pet = Summon(*caster, ImpPetId);

	// 100 from the creature x 2.0 from the pet entry
	REQUIRE(pet->GetMaxHealth() == 200);
	REQUIRE(pet->GetHealth() == 200);

	ApplyBonus(*pet, aura_type::ModMaxHealthPct, 10);
	CHECK(pet->GetMaxHealth() == 220);
	CHECK(pet->GetHealth() == 200);

	// The owner's bonus keeps the pet's share of health.
	pet->Set<uint32>(object_fields::Health, 110);
	proto::SpellEntry& talent = AddAuraSpell(PetTalentId, aura_type::ModPetStatsPct, 50);
	talent.mutable_effects(0)->set_miscvaluea(pet_stat_kind::Health);
	Apply(*caster, *caster, talent);
	CHECK(pet->GetMaxHealth() == 330);
	CHECK(pet->GetHealth() == 165);

	pet->Set<uint32>(object_fields::Health, 330);
	RemoveBonus(*pet);
	CHECK(pet->GetMaxHealth() == 300);
	CHECK(pet->GetHealth() == 300);
}

TEST_CASE_METHOD(StageEffectFixture, "ModRageGenerationPct works without attribute sources", "[stage_effects]")
{
	ApplyBonus(*target, aura_type::ModRageGenerationPct, 5);
	CHECK(target->GetRageGenerationBonusPct() == Approx(5.0f));
	ApplyBonus(*target, aura_type::ModRageGenerationPct, 20, OtherBonusSpellId);
	CHECK(target->GetRageGenerationBonusPct() == Approx(25.0f));
	RemoveBonus(*target);
	RemoveBonus(*target, OtherBonusSpellId);
	CHECK(target->GetRageGenerationBonusPct() == Approx(0.0f));
}

TEST_CASE_METHOD(StageEffectFixture, "EnergizePct restores a share of the maximum and is logged like Energize", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::EnergizePct, 2).mutable_effects(0)->set_miscvaluea(power_type::Mana);

	SetMana(100, 500);
	CastEnergize();
	CHECK(target->Get<uint32>(object_fields::Mana) == 110);
	REQUIRE(clientWatcher->energizes.size() == 1);
	const AmountLog& log = clientWatcher->energizes.front();
	CHECK(log.target == target->GetGuid());
	CHECK(log.caster == caster->GetGuid());
	CHECK(log.spellId == ActionSpellId);
	CHECK(log.powerType == power_type::Mana);
	CHECK(log.amount == 10);

	// Never above the maximum, and the log says what arrived.
	SetMana(496, 500);
	CastEnergize();
	CHECK(target->Get<uint32>(object_fields::Mana) == 500);
	REQUIRE(clientWatcher->energizes.size() == 2);
	CHECK(clientWatcher->energizes.back().amount == 4);
}

TEST_CASE_METHOD(StageEffectFixture, "EnergizePct restores at least one point of a small pool", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::EnergizePct, 1).mutable_effects(0)->set_miscvaluea(power_type::Mana);

	SECTION("Cast directly")
	{
		SetMana(10, 60);
		CastEnergize();
	}

	SECTION("Cast by a tick")
	{
		proto::SpellEntry& periodic = AddAuraSpell(OtherBonusSpellId, aura_type::PeriodicTriggerSpell, 0);
		periodic.mutable_effects(0)->set_triggerspell(ActionSpellId);
		periodic.mutable_effects(0)->set_amplitude(20);
		periodic.mutable_effects(0)->set_targetb(spell_effect_targets::Caster);
		project.spells.getById(ActionSpellId)->mutable_effects(0)->set_targeta(spell_effect_targets::Caster);
		SetMana(10, 60);
		Apply(*target, *target, periodic, 20);
		REQUIRE(RunUntil([this] { return !clientWatcher->energizes.empty(); }));
	}

	REQUIRE(clientWatcher->energizes.size() == 1);
	CHECK(clientWatcher->energizes.front().amount == 1);
	CHECK(target->Get<uint32>(object_fields::Mana) == 11);
}

TEST_CASE_METHOD(StageEffectFixture, "EnergizePct with zero percent restores nothing", "[stage_effects]")
{
	AddEffectSpell(ActionSpellId, spell_effects::EnergizePct, 0).mutable_effects(0)->set_miscvaluea(power_type::Mana);

	SetMana(10, 60);
	CastEnergize();
	CHECK(target->Get<uint32>(object_fields::Mana) == 10);
}

TEST_CASE_METHOD(StageEffectFixture, "EnergizePct restores rage and energy", "[stage_effects]")
{
	const auto power = GENERATE(power_type::Rage, power_type::Energy);
	AddEffectSpell(ActionSpellId, spell_effects::EnergizePct, 20).mutable_effects(0)->set_miscvaluea(power);

	// Straight through the handler: rage and energy change by themselves while time passes.
	target->Set<uint32>(object_fields::PowerType, power);
	target->Set<uint32>(object_fields::MaxMana + power, 100);
	target->Set<int32>(object_fields::Mana + power, 10);
	REQUIRE(CastAt(*caster, ActionSpellId, target.get()) == spell_cast_result::CastOkay);
	REQUIRE(clientWatcher->energizes.size() == 1);
	CHECK(clientWatcher->energizes.front().powerType == static_cast<uint32>(power));
	CHECK(clientWatcher->energizes.front().amount == 20);
	CHECK(target->Get<int32>(object_fields::Mana + power) == 30);
}

TEST_CASE_METHOD(StageEffectFixture, "EnergizePct is silent for a target without that power", "[stage_effects]")
{
	proto::SpellEffect& effect = *AddEffectSpell(ActionSpellId, spell_effects::EnergizePct, 20).mutable_effects(0);
	SetMana(100, 500);

	SECTION("Another power type")
	{
		effect.set_miscvaluea(power_type::Rage);
	}

	SECTION("An empty pool")
	{
		effect.set_miscvaluea(power_type::Mana);
		SetMana(0, 0);
	}

	SECTION("No power at all")
	{
		effect.set_miscvaluea(power_type::Health);
	}

	const int32 mana = target->Get<int32>(object_fields::Mana);
	const int32 rage = target->Get<int32>(object_fields::Rage);
	CastEnergize();
	CHECK(clientWatcher->energizes.empty());
	CHECK(target->Get<int32>(object_fields::Mana) == mana);
	CHECK(target->Get<int32>(object_fields::Rage) == rage);
}

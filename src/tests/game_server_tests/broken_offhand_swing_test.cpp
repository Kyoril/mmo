// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// A broken weapon counts as not equipped, so a dual wielder whose off-hand weapon breaks in a fight
// stops swinging it. The main hand keeps going, and a repair brings the off-hand swings back.

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

using namespace mmo;
using namespace mmo::pet_tests;

namespace
{
	constexpr uint32 MainhandSpellId = 970;
	constexpr uint32 OffhandSpellId = 971;
	constexpr uint32 MainhandItemId = 9300;
	constexpr uint32 OffhandItemId = 9301;

	/// Each hand swings with its own auto-attack spell, which leaves its own aura on the victim: the
	/// auras tell which hand swung.
	struct BrokenOffhandFixture : PersistentPetFixture
	{
		BrokenOffhandFixture()
		{
			AddMarkerSpell(MainhandSpellId);
			AddMarkerSpell(OffhandSpellId);
			mainClass->set_mainhand_auto_attack_spell(MainhandSpellId);
			mainClass->set_offhand_auto_attack_spell(OffhandSpellId);

			mainhand = AddWeapon(MainhandItemId);
			offhand = AddWeapon(OffhandItemId);
		}

		void AddMarkerSpell(const uint32 id)
		{
			auto* spell = project.spells.add(id);
			spell->set_name("Swing Marker");
			spell->add_attributes(0);
			spell->add_attributes(0);
			spell->set_duration(30000);
			auto* effect = spell->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::ApplyAura);
			effect->set_aura(aura_type::Dummy);
			effect->set_targeta(spell_effect_targets::TargetEnemy);
		}

		proto::ItemEntry* AddWeapon(const uint32 id)
		{
			auto* item = weapon_tests::AddEquipItem(project, id, weapon_tests::ClassWeapon, 1);
			item->set_delay(200);
			item->set_durability(100);
			return item;
		}

		static uint16 OffhandSlot()
		{
			return InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Offhand).GetAbsolute();
		}

		/// Whether a hand swings from now on.
		bool Swings(GameUnitS& victim, const uint32 markerSpellId, const std::chrono::milliseconds timeout)
		{
			victim.RemoveAuraBySpellId(markerSpellId);
			return RunUntil([&] { return victim.HasAuraSpell(markerSpellId); }, timeout);
		}

		proto::ItemEntry* mainhand = nullptr;
		proto::ItemEntry* offhand = nullptr;
	};
}

TEST_CASE_METHOD(BrokenOffhandFixture, "A broken off-hand weapon stops swinging until it is repaired", "[broken_offhand]")
{
	const auto player = SpawnPlayer(4);
	weapon_tests::Equip(*player, project, *mainhand, player_equipment_slots::Mainhand);
	weapon_tests::Equip(*player, project, *offhand, player_equipment_slots::Offhand);
	player->NotifyCanDualWield(true);

	const auto creature = SpawnCreature(*rockUnit, Vector3(1.0f, 0.0f, 0.0f));
	player->StartAttack(creature);
	REQUIRE(player->IsAttacking(creature));

	const auto longWait = std::chrono::milliseconds(8000);
	REQUIRE(Swings(*creature, MainhandSpellId, longWait));
	REQUIRE(Swings(*creature, OffhandSpellId, longWait));

	const auto item = player->GetInventory().GetItemAtSlot(OffhandSlot());
	REQUIRE(item);
	player->ApplyItemStats(*item, false);
	item->Set<uint32>(object_fields::Durability, 0);
	REQUIRE(item->IsBroken());

	CHECK_FALSE(Swings(*creature, OffhandSpellId, std::chrono::milliseconds(5000)));
	CHECK(Swings(*creature, MainhandSpellId, longWait));

	player->GetInventory().RepairItem(OffhandSlot());
	REQUIRE_FALSE(item->IsBroken());
	CHECK(Swings(*creature, OffhandSpellId, longWait));
}

TEST_CASE_METHOD(BrokenOffhandFixture, "Starting the attack again does not bring the next off-hand swing forward", "[broken_offhand]")
{
	constexpr uint32 offhandDelay = 1000;
	offhand->set_delay(offhandDelay);

	const auto player = SpawnPlayer(4);
	weapon_tests::Equip(*player, project, *mainhand, player_equipment_slots::Mainhand);
	weapon_tests::Equip(*player, project, *offhand, player_equipment_slots::Offhand);
	player->NotifyCanDualWield(true);

	const auto creature = SpawnCreature(*rockUnit, Vector3(1.0f, 0.0f, 0.0f));
	player->StartAttack(creature);

	const auto longWait = std::chrono::milliseconds(8000);
	REQUIRE(Swings(*creature, OffhandSpellId, longWait));

	const GameTime swungBefore = GetAsyncTimeMs();
	player->StopAttack();
	player->StartAttack(creature);
	REQUIRE(player->IsAttacking(creature));
	REQUIRE(Swings(*creature, OffhandSpellId, longWait));

	// It used to come after half the time
	CHECK(GetAsyncTimeMs() - swungBefore >= offhandDelay * 3 / 4);
}

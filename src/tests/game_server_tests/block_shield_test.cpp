// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Players block with a shield only: the Block passive alone is not enough. Creatures have no
// equipment slots and block as soon as they know the passive.

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

using namespace mmo;

namespace
{
	constexpr uint32 BlockSpellId = 720;
	constexpr uint32 ShieldItemId = 1600;
	constexpr uint32 OffhandSwordItemId = 1601;
	constexpr uint32 SubOneHandSword = 1;
	constexpr uint32 SubShield = 9;
	constexpr uint32 ShieldProficiency = 14;

	struct BlockFixture : pet_tests::PersistentPetFixture
	{
		BlockFixture()
		{
			auto* block = project.spells.add(BlockSpellId);
			block->set_name("Block");
			block->add_attributes(spell_attributes::Passive);
			block->add_attributes(0);
			auto* effect = block->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::Block);
			effect->set_targeta(spell_effect_targets::Caster);

			shield = weapon_tests::AddEquipItem(project, ShieldItemId, weapon_tests::ClassArmor, SubShield, ShieldProficiency);
			shield->set_inventorytype(inventory_type::Shield);
			shield->set_durability(50);

			offhandSword = weapon_tests::AddEquipItem(project, OffhandSwordItemId, weapon_tests::ClassWeapon, SubOneHandSword);
		}

		static uint16 OffhandSlot()
		{
			return InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Offhand).GetAbsolute();
		}

		proto::ItemEntry* shield = nullptr;
		proto::ItemEntry* offhandSword = nullptr;
	};
}

TEST_CASE_METHOD(BlockFixture, "A player blocks only while a usable shield is equipped", "[block]")
{
	const auto player = SpawnPlayer(4);
	player->AddProficiency(ShieldProficiency);
	player->AddSpell(BlockSpellId);

	SECTION("nothing in the off hand")
	{
		CHECK_FALSE(player->CanBlock());
		CHECK(player->BlockChance() == Approx(0.0f));
	}

	SECTION("a weapon in the off hand")
	{
		weapon_tests::Equip(*player, project, *offhandSword, player_equipment_slots::Offhand);
		CHECK_FALSE(player->CanBlock());
		CHECK(player->BlockChance() == Approx(0.0f));
	}

	SECTION("a shield, until it is taken off")
	{
		weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);
		CHECK(player->CanBlock());
		CHECK(player->BlockChance() > 0.0f);

		REQUIRE(player->GetInventory().RemoveItem(OffhandSlot()) == inventory_change_failure::Okay);
		CHECK_FALSE(player->CanBlock());
		CHECK(player->BlockChance() == Approx(0.0f));
	}

	SECTION("a broken shield")
	{
		weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);
		const auto item = player->GetInventory().GetItemAtSlot(OffhandSlot());
		REQUIRE(item);
		item->Set<uint32>(object_fields::Durability, 0);
		REQUIRE(item->IsBroken());
		CHECK_FALSE(player->CanBlock());
	}
}

TEST_CASE_METHOD(BlockFixture, "A shield without the Block passive does not block", "[block]")
{
	const auto player = SpawnPlayer(4);
	player->AddProficiency(ShieldProficiency);
	weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);

	CHECK_FALSE(player->CanBlock());
}

TEST_CASE_METHOD(BlockFixture, "A creature with the Block passive needs no shield", "[block]")
{
	const auto creature = SpawnCreature(*boarUnit);
	creature->AddSpell(BlockSpellId);

	CHECK(creature->CanBlock());
	CHECK(creature->BlockChance() > 0.0f);
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The Block passive follows its weapon requirement (item class Armor, subclass Shield), like the
// weapon-bound passive auras in weapon_bound_aura_test.cpp: a player blocks with a usable shield only.
// Creatures have no equipment slots and block as soon as they know the passive.

#include "catch.hpp"
#include "real_data_fixture.h"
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
			block = project.spells.add(BlockSpellId);
			block->set_name("Block");
			block->add_attributes(spell_attributes::Passive);
			block->add_attributes(0);
			block->set_itemclass(weapon_tests::ClassArmor);
			block->set_itemsubclassmask(1u << SubShield);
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

		proto::SpellEntry* block = nullptr;
		proto::ItemEntry* shield = nullptr;
		proto::ItemEntry* offhandSword = nullptr;
	};
}

TEST_CASE_METHOD(BlockFixture, "A shield-bound Block passive works only while a usable shield is equipped", "[block]")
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
		player->RefreshWeaponBoundAuras();
		CHECK_FALSE(player->CanBlock());
	}

	SECTION("a shield, until it is taken off")
	{
		// Not refreshed by hand: the equipment change itself has to do it.
		weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);
		REQUIRE(RunUntil([&player] { return player->CanBlock(); }));
		CHECK(player->BlockChance() > 0.0f);

		REQUIRE(player->GetInventory().RemoveItem(OffhandSlot()) == inventory_change_failure::Okay);
		CHECK(RunUntil([&player] { return !player->CanBlock(); }));
		CHECK(player->BlockChance() == Approx(0.0f));
	}

	SECTION("a broken shield")
	{
		weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);
		player->RefreshWeaponBoundAuras();
		REQUIRE(player->CanBlock());

		const auto item = player->GetInventory().GetItemAtSlot(OffhandSlot());
		REQUIRE(item);
		player->ApplyItemStats(*item, false);
		item->Set<uint32>(object_fields::Durability, 0);
		REQUIRE(item->IsBroken());
		player->RefreshWeaponBoundAuras();
		CHECK_FALSE(player->CanBlock());
	}

	SECTION("a shield the player lacks the proficiency for")
	{
		player->RemoveProficiency(ShieldProficiency);
		weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);
		player->RefreshWeaponBoundAuras();
		CHECK_FALSE(player->CanBlock());
	}
}

TEST_CASE_METHOD(BlockFixture, "The Block passive learned with a shield in hand works at once", "[block]")
{
	const auto player = SpawnPlayer(4);
	player->AddProficiency(ShieldProficiency);
	weapon_tests::Equip(*player, project, *shield, player_equipment_slots::Offhand);
	player->AddSpell(BlockSpellId);
	CHECK(player->CanBlock());

	player->RemoveSpell(BlockSpellId);
	CHECK_FALSE(player->CanBlock());
}

TEST_CASE_METHOD(BlockFixture, "A Block passive without a weapon requirement needs no shield", "[block]")
{
	block->clear_itemclass();
	block->clear_itemsubclassmask();

	const auto player = SpawnPlayer(4);
	player->AddSpell(BlockSpellId);
	player->RefreshWeaponBoundAuras();

	CHECK(player->CanBlock());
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

TEST_CASE_METHOD(real_data::RealDataFixture, "The Warrior's Block spell needs a shield in the game data", "[block]")
{
	REQUIRE_REAL_DATA();

	constexpr uint32 WarriorBlockSpellId = 36;
	constexpr uint32 RecruitsTrainingShieldId = 143;

	const auto player = SpawnCharacter(real_data::Warrior);
	player->AddProficiency(ShieldProficiency);
	player->AddSpell(WarriorBlockSpellId);
	REQUIRE(player->HasSpell(WarriorBlockSpellId));
	CHECK_FALSE(player->CanBlock());

	const auto* trainingShield = project.items.getById(RecruitsTrainingShieldId);
	REQUIRE(trainingShield);
	weapon_tests::Equip(*player, project, *trainingShield, player_equipment_slots::Offhand);
	player->RefreshWeaponBoundAuras();
	CHECK(player->CanBlock());
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/spells/weapon_requirement.h"
#include "game_server/objects/game_item_s.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/spells.pb.h"
#include "shared/proto_data/project.h"

#include "catch.hpp"
#include "persistent_pet_fixture.h"
#include "weapon_test_helpers.h"

using namespace mmo;

namespace
{
	constexpr uint32 ClassWeapon = 1;
	constexpr uint32 ClassArmor = 2;
	constexpr uint32 SubOneHandSword = 1;
	constexpr uint32 SubTwoHandSword = 2;
	constexpr uint32 SubShield = 9;
	constexpr uint32 SubSpear = 28;

	proto::ItemEntry MakeItem(const uint32 itemClass, const uint32 subclass)
	{
		proto::ItemEntry item;
		item.set_id(1000 + subclass);
		item.set_itemclass(itemClass);
		item.set_subclass(subclass);
		return item;
	}

	proto::SpellEntry MakeSpell(const int32 itemClass, const uint32 mask)
	{
		proto::SpellEntry spell;
		spell.set_id(700);
		spell.set_itemclass(itemClass);
		spell.set_itemsubclassmask(mask);
		return spell;
	}
}

TEST_CASE("A spell without itemclass has no weapon requirement", "[weapon_req]")
{
	const proto::SpellEntry spell = MakeSpell(0, 0);
	const proto::ItemEntry sword = MakeItem(ClassWeapon, SubOneHandSword);

	CHECK_FALSE(HasWeaponRequirement(spell));
	CHECK(MeetsWeaponRequirement(spell, nullptr, nullptr));
	CHECK(MeetsWeaponRequirement(spell, &sword, nullptr));
}

TEST_CASE("A weapon mask checks the main hand subclass", "[weapon_req]")
{
	const proto::SpellEntry spell = MakeSpell(ClassWeapon, 1u << SubSpear);
	const proto::ItemEntry spear = MakeItem(ClassWeapon, SubSpear);
	const proto::ItemEntry twoHander = MakeItem(ClassWeapon, SubTwoHandSword);

	CHECK(HasWeaponRequirement(spell));
	CHECK(MeetsWeaponRequirement(spell, &spear, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(spell, &twoHander, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(spell, nullptr, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(spell, nullptr, &spear));
}

TEST_CASE("An armor mask checks the off hand subclass", "[weapon_req]")
{
	const proto::SpellEntry spell = MakeSpell(ClassArmor, 1u << SubShield);
	const proto::ItemEntry shield = MakeItem(ClassArmor, SubShield);
	const proto::ItemEntry sword = MakeItem(ClassWeapon, SubOneHandSword);

	CHECK(MeetsWeaponRequirement(spell, nullptr, &shield));
	CHECK_FALSE(MeetsWeaponRequirement(spell, nullptr, &sword));
	CHECK_FALSE(MeetsWeaponRequirement(spell, &shield, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(spell, nullptr, nullptr));
}

TEST_CASE("RequiresOffhandWeapon needs a weapon in the off hand", "[weapon_req]")
{
	proto::SpellEntry spell = MakeSpell(ClassWeapon, (1u << 1) | (1u << 3) | (1u << 5));
	spell.add_attributes(0);
	spell.add_attributes(spell_attributes_b::RequiresOffhandWeapon);

	const proto::ItemEntry sword = MakeItem(ClassWeapon, SubOneHandSword);
	const proto::ItemEntry shield = MakeItem(ClassArmor, SubShield);

	CHECK(HasWeaponRequirement(spell));
	CHECK(MeetsWeaponRequirement(spell, &sword, &sword));
	CHECK_FALSE(MeetsWeaponRequirement(spell, &sword, &shield));
	CHECK_FALSE(MeetsWeaponRequirement(spell, &sword, nullptr));
}

TEST_CASE("RequiresOffhandWeapon alone counts as a requirement", "[weapon_req]")
{
	proto::SpellEntry spell = MakeSpell(0, 0);
	spell.add_attributes(0);
	spell.add_attributes(spell_attributes_b::RequiresOffhandWeapon);

	const proto::ItemEntry sword = MakeItem(ClassWeapon, SubOneHandSword);

	CHECK(HasWeaponRequirement(spell));
	CHECK(MeetsWeaponRequirement(spell, nullptr, &sword));
	CHECK_FALSE(MeetsWeaponRequirement(spell, nullptr, nullptr));
}

TEST_CASE("IsCompatibleWithSpell treats itemclass 0 as no requirement", "[weapon_req]")
{
	static proto::Project project;
	// GameItemS keeps a reference to its entry, so the entry must outlive the item.
	const proto::ItemEntry entry = MakeItem(ClassWeapon, SubTwoHandSword);
	GameItemS item(project, entry);

	CHECK(item.IsCompatibleWithSpell(MakeSpell(0, 0)));
	CHECK(item.IsCompatibleWithSpell(MakeSpell(ClassWeapon, 1u << SubTwoHandSword)));
	CHECK_FALSE(item.IsCompatibleWithSpell(MakeSpell(ClassWeapon, 1u << SubSpear)));
	CHECK_FALSE(item.IsCompatibleWithSpell(MakeSpell(ClassArmor, 0)));
}

namespace
{
	constexpr uint32 SpearStrikeId = 710;
	constexpr uint32 SpearPassiveId = 711;

	struct WeaponCastFixture : pet_tests::PersistentPetFixture
	{
		WeaponCastFixture()
		{
			spearItem = weapon_tests::AddEquipItem(project, 1500, weapon_tests::ClassWeapon, weapon_tests::SubSpear, weapon_tests::SpearProficiency);
			spearItem->set_durability(50);

			auto* strike = project.spells.add(SpearStrikeId);
			strike->set_name("Spear Strike");
			strike->add_attributes(0);
			strike->add_attributes(0);
			strike->set_itemclass(weapon_tests::ClassWeapon);
			strike->set_itemsubclassmask(1u << weapon_tests::SubSpear);
			auto* effect = strike->add_effects();
			effect->set_index(0);
			effect->set_type(spell_effects::Dummy);
			effect->set_targeta(spell_effect_targets::Caster);

			auto* passive = project.spells.add(SpearPassiveId);
			passive->set_name("Spear Passive");
			passive->add_attributes(spell_attributes::Passive);
			passive->add_attributes(0);
			passive->set_itemclass(weapon_tests::ClassWeapon);
			passive->set_itemsubclassmask(1u << weapon_tests::SubSpear);
			auto* passiveEffect = passive->add_effects();
			passiveEffect->set_index(0);
			passiveEffect->set_type(spell_effects::Dummy);
			passiveEffect->set_targeta(spell_effect_targets::Caster);
		}

		/// Gives the player the spear proficiency, equips the spear in the main hand and breaks it (durability 0).
		void EquipBrokenSpear(GamePlayerS& player)
		{
			player.AddProficiency(weapon_tests::SpearProficiency);
			weapon_tests::Equip(player, project, *spearItem, player_equipment_slots::Mainhand);
			const auto item = player.GetInventory().GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Mainhand).GetAbsolute());
			REQUIRE(item);
			item->Set<uint32>(object_fields::Durability, 0);
			REQUIRE(item->IsBroken());
		}

		proto::ItemEntry* spearItem = nullptr;
	};
}

TEST_CASE_METHOD(WeaponCastFixture, "A broken weapon does not meet the weapon requirement", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearStrikeId);
	EquipBrokenSpear(*player);

	CHECK_FALSE(player->MeetsWeaponRequirement(*project.spells.getById(SpearStrikeId)));
	CHECK(CastAt(*player, SpearStrikeId, nullptr) == spell_cast_result::FailedEquippedItemRequirement);
}

TEST_CASE_METHOD(WeaponCastFixture, "An active spell requiring a spear fails without one", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearStrikeId);

	CHECK(CastAt(*player, SpearStrikeId, nullptr) == spell_cast_result::FailedEquippedItemRequirement);
}

TEST_CASE_METHOD(WeaponCastFixture, "An active spell requiring a spear casts with one", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearStrikeId);
	player->AddProficiency(weapon_tests::SpearProficiency);
	weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);

	CHECK(CastAt(*player, SpearStrikeId, nullptr) != spell_cast_result::FailedEquippedItemRequirement);
}

TEST_CASE_METHOD(WeaponCastFixture, "A spear without proficiency does not satisfy the requirement", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearStrikeId);
	weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);

	CHECK(player->GetUsableEquippedEntry(player_equipment_slots::Mainhand) == nullptr);
	CHECK(CastAt(*player, SpearStrikeId, nullptr) == spell_cast_result::FailedEquippedItemRequirement);
}

TEST_CASE_METHOD(WeaponCastFixture, "Passive spells are not cast-checked for weapons", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddSpell(SpearPassiveId);

	CHECK(player->HasSpell(SpearPassiveId));
}

TEST_CASE_METHOD(WeaponCastFixture, "Removing the weapon during the cast time fails the cast", "[weapon_req]")
{
	auto* spell = project.spells.add(712);
	spell->set_name("Slow Spear Bind");
	spell->add_attributes(0);
	spell->add_attributes(0);
	spell->set_casttime(1500);
	spell->set_itemclass(weapon_tests::ClassWeapon);
	spell->set_itemsubclassmask(1u << weapon_tests::SubSpear);
	auto* effect = spell->add_effects();
	effect->set_index(0);
	effect->set_type(spell_effects::GrantPersistentPet);
	effect->set_targeta(spell_effect_targets::Caster);
	effect->set_miscvaluea(pet_tests::ImpPetId);

	const auto player = SpawnPlayer(4);
	player->AddProficiency(weapon_tests::SpearProficiency);
	const uint16 mainhand = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Mainhand).GetAbsolute();

	SECTION("the weapon stays equipped")
	{
		weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);
		SpellTargetMap targetMap;
		targetMap.SetTargetMap(spell_cast_target_flags::Self);
		REQUIRE(player->CastSpell(targetMap, *spell, 1500, false, 0, true) == spell_cast_result::CastOkay);
		CHECK(RunUntil([&] { return !player->GetStoredPets().empty(); }));
	}

	SECTION("the weapon is removed")
	{
		weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);
		SpellTargetMap targetMap;
		targetMap.SetTargetMap(spell_cast_target_flags::Self);
		REQUIRE(player->CastSpell(targetMap, *spell, 1500, false, 0, true) == spell_cast_result::CastOkay);
		CHECK(player->GetInventory().RemoveItem(mainhand) == inventory_change_failure::Okay);
		CHECK(player->GetUsableEquippedEntry(player_equipment_slots::Mainhand) == nullptr);
		RunFor(std::chrono::milliseconds(2500));
		CHECK(player->GetStoredPets().empty());
	}
}

namespace
{
	constexpr float SpearReachBonus = 1.5f;

	/// Weapon fixture whose spear subclass carries a reach bonus.
	struct WeaponReachFixture : WeaponCastFixture
	{
		WeaponReachFixture()
		{
			auto* spearSubclass = project.itemSubclasses.add(weapon_tests::SubSpear);
			spearSubclass->set_name("Spear");
			spearSubclass->set_melee_reach_bonus(SpearReachBonus);

			auto* swordSubclass = project.itemSubclasses.add(weapon_tests::SubTwoHandSword);
			swordSubclass->set_name("Two-Handed Sword");

			swordItem = weapon_tests::AddEquipItem(project, 1501, weapon_tests::ClassWeapon, weapon_tests::SubTwoHandSword);
		}

		proto::ItemEntry* swordItem = nullptr;
	};
}

TEST_CASE_METHOD(WeaponReachFixture, "A spear extends the player's auto-attack reach", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	player->AddProficiency(weapon_tests::SpearProficiency);
	weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);

	CHECK(player->GetMeleeAttackReach() == Approx(player->GetMeleeReach() + SpearReachBonus));
}

TEST_CASE_METHOD(WeaponReachFixture, "Weapon reach does not change the player's reach as a target", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	const float unarmedReach = player->GetMeleeReach();

	player->AddProficiency(weapon_tests::SpearProficiency);
	weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);

	CHECK(player->GetMeleeReach() == Approx(unarmedReach));
}

TEST_CASE_METHOD(WeaponReachFixture, "No weapon or a weapon without bonus adds no reach", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	CHECK(player->GetMeleeAttackReach() == Approx(player->GetMeleeReach()));

	weapon_tests::Equip(*player, project, *swordItem, player_equipment_slots::Mainhand);
	CHECK(player->GetMeleeAttackReach() == Approx(player->GetMeleeReach()));
}

TEST_CASE_METHOD(WeaponReachFixture, "A spear without proficiency adds no reach", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	weapon_tests::Equip(*player, project, *spearItem, player_equipment_slots::Mainhand);

	CHECK(player->GetMeleeAttackReach() == Approx(player->GetMeleeReach()));
}

TEST_CASE_METHOD(WeaponReachFixture, "A broken spear gives no reach bonus", "[weapon_req]")
{
	const auto player = SpawnPlayer(4);
	EquipBrokenSpear(*player);

	CHECK(player->GetMeleeAttackReach() == Approx(player->GetMeleeReach()));
}

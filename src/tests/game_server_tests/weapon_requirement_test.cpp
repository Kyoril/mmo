// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/spells/weapon_requirement.h"
#include "game_server/objects/game_item_s.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/spells.pb.h"
#include "shared/proto_data/project.h"

#include "catch.hpp"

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
	GameItemS item(project, MakeItem(ClassWeapon, SubTwoHandSword));

	CHECK(item.IsCompatibleWithSpell(MakeSpell(0, 0)));
	CHECK(item.IsCompatibleWithSpell(MakeSpell(ClassWeapon, 1u << SubTwoHandSword)));
	CHECK_FALSE(item.IsCompatibleWithSpell(MakeSpell(ClassWeapon, 1u << SubSpear)));
	CHECK_FALSE(item.IsCompatibleWithSpell(MakeSpell(ClassArmor, 0)));
}

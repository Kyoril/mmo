// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The weapon requirement shared by the server's cast checks and the client's tooltips: matching
// against the equipped weapons and the name of the requirement shown in spell tooltips.

#include "game/weapon_requirement.h"

#include "catch.hpp"

#include <string>

using namespace mmo;

namespace
{
	constexpr uint32 ClassWeapon = 1;
	constexpr uint32 ClassArmor = 2;

	constexpr EquippedWeapon OneHandSword{ ClassWeapon, 1 };
	constexpr EquippedWeapon TwoHandSword{ ClassWeapon, 2 };
	constexpr EquippedWeapon Spear{ ClassWeapon, 28 };
	constexpr EquippedWeapon Shield{ ClassArmor, 9 };

	WeaponRequirement Make(const uint32 itemClass, const uint32 mask, const bool offhand = false)
	{
		return WeaponRequirement{ itemClass, mask, offhand };
	}
}

TEST_CASE("No requirement is always met and has no tooltip line", "[weapon_req]")
{
	const WeaponRequirement none;
	CHECK_FALSE(none.IsSet());
	CHECK(MeetsWeaponRequirement(none, nullptr, nullptr));
	CHECK(GetWeaponRequirementTextKey(none) == nullptr);
}

TEST_CASE("A spear requirement checks the main hand", "[weapon_req]")
{
	const WeaponRequirement spear = Make(ClassWeapon, 0x10000000);
	CHECK(MeetsWeaponRequirement(spear, &Spear, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(spear, &TwoHandSword, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(spear, nullptr, &Spear));
	CHECK_FALSE(MeetsWeaponRequirement(spear, nullptr, nullptr));
	CHECK(std::string(GetWeaponRequirementTextKey(spear)) == "SPELL_REQUIRES_SPEAR");
}

TEST_CASE("A two-hander requirement accepts the two-handed subclasses", "[weapon_req]")
{
	const WeaponRequirement twoHand = Make(ClassWeapon, 0x54);
	CHECK(MeetsWeaponRequirement(twoHand, &TwoHandSword, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(twoHand, &OneHandSword, nullptr));
	CHECK(std::string(GetWeaponRequirementTextKey(twoHand)) == "SPELL_REQUIRES_TWO_HANDED_WEAPON");
}

TEST_CASE("A dual wield requirement needs a weapon in the off hand", "[weapon_req]")
{
	const WeaponRequirement dualWield = Make(ClassWeapon, 0xAA, true);
	CHECK(MeetsWeaponRequirement(dualWield, &OneHandSword, &OneHandSword));
	CHECK_FALSE(MeetsWeaponRequirement(dualWield, &OneHandSword, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(dualWield, &OneHandSword, &Shield));
	CHECK_FALSE(MeetsWeaponRequirement(dualWield, &TwoHandSword, &OneHandSword));
	CHECK(std::string(GetWeaponRequirementTextKey(dualWield)) == "SPELL_REQUIRES_DUAL_WIELD");
	CHECK(std::string(GetWeaponRequirementTextKey(Make(0, 0, true))) == "SPELL_REQUIRES_DUAL_WIELD");
}

TEST_CASE("A shield requirement checks the off hand", "[weapon_req]")
{
	const WeaponRequirement shield = Make(ClassArmor, 0x200);
	CHECK(MeetsWeaponRequirement(shield, &OneHandSword, &Shield));
	CHECK_FALSE(MeetsWeaponRequirement(shield, &Shield, nullptr));
	CHECK_FALSE(MeetsWeaponRequirement(shield, &OneHandSword, &OneHandSword));
	CHECK(std::string(GetWeaponRequirementTextKey(shield)) == "SPELL_REQUIRES_SHIELD");
}

TEST_CASE("An unknown mask reads as a matching weapon", "[weapon_req]")
{
	CHECK(std::string(GetWeaponRequirementTextKey(Make(ClassWeapon, 1u << 1))) == "SPELL_REQUIRES_MATCHING_WEAPON");
	CHECK(std::string(GetWeaponRequirementTextKey(Make(ClassWeapon, 0))) == "SPELL_REQUIRES_MATCHING_WEAPON");
	CHECK(std::string(GetWeaponRequirementTextKey(Make(ClassWeapon, 0x10000000, true))) == "SPELL_REQUIRES_MATCHING_WEAPON");
}

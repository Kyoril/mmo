// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "weapon_requirement.h"

namespace mmo
{
	namespace
	{
		constexpr uint32 ItemClassWeapon = 1;
		constexpr uint32 ItemClassArmor = 2;

		// Subclass masks of the Warrior weapon paths.
		constexpr uint32 SpearMask = 1u << 28;
		constexpr uint32 TwoHandedMask = (1u << 2) | (1u << 4) | (1u << 6);
		constexpr uint32 OneHandedMask = (1u << 1) | (1u << 3) | (1u << 5) | (1u << 7);
		constexpr uint32 ShieldMask = 1u << 9;

		bool ItemMatches(const WeaponRequirement& requirement, const EquippedWeapon* item)
		{
			if (item == nullptr || item->itemClass != requirement.itemClass)
			{
				return false;
			}

			if (requirement.subclassMask != 0)
			{
				if (item->subclass > 31 || (requirement.subclassMask & (1u << item->subclass)) == 0)
				{
					return false;
				}
			}

			return true;
		}
	}

	bool MeetsWeaponRequirement(const WeaponRequirement& requirement, const EquippedWeapon* mainHand, const EquippedWeapon* offHand)
	{
		if (requirement.requiresOffhandWeapon && (offHand == nullptr || offHand->itemClass != ItemClassWeapon))
		{
			return false;
		}

		switch (requirement.itemClass)
		{
		case 0:
			return true;
		case ItemClassArmor:
			return ItemMatches(requirement, offHand);
		case ItemClassWeapon:
		default:
			return ItemMatches(requirement, mainHand);
		}
	}

	const char* GetWeaponRequirementTextKey(const WeaponRequirement& requirement)
	{
		if (!requirement.IsSet())
		{
			return nullptr;
		}

		if (requirement.requiresOffhandWeapon)
		{
			const bool anyOneHander = requirement.itemClass == 0 ||
				(requirement.itemClass == ItemClassWeapon && (requirement.subclassMask == 0 || requirement.subclassMask == OneHandedMask));
			return anyOneHander ? "SPELL_REQUIRES_DUAL_WIELD" : "SPELL_REQUIRES_MATCHING_WEAPON";
		}

		if (requirement.itemClass == ItemClassWeapon && requirement.subclassMask == SpearMask)
		{
			return "SPELL_REQUIRES_SPEAR";
		}

		if (requirement.itemClass == ItemClassWeapon && requirement.subclassMask == TwoHandedMask)
		{
			return "SPELL_REQUIRES_TWO_HANDED_WEAPON";
		}

		if (requirement.itemClass == ItemClassArmor && requirement.subclassMask == ShieldMask)
		{
			return "SPELL_REQUIRES_SHIELD";
		}

		return "SPELL_REQUIRES_MATCHING_WEAPON";
	}
}

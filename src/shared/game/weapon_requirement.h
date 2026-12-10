// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/spell.h"

namespace mmo
{
	/// The equipped weapons a spell needs: an item class (1 = weapon in the main hand, 2 = armor,
	///	i.e. a shield, in the off hand), the allowed subclasses (bit 1u << subclass, 0 = any) and
	///	whether the off hand must hold a weapon (RequiresOffhandWeapon, dual wield).
	struct WeaponRequirement
	{
		uint32 itemClass = 0;
		uint32 subclassMask = 0;
		bool requiresOffhandWeapon = false;

		/// Checks whether the requirement restricts the equipped weapons at all.
		[[nodiscard]] bool IsSet() const noexcept { return itemClass != 0 || requiresOffhandWeapon; }
	};

	/// Class and subclass of a usable item in a weapon slot. Callers pass nullptr for an empty slot
	///	and for an item that does not count as equipped (broken).
	struct EquippedWeapon
	{
		uint32 itemClass = 0;
		uint32 subclass = 0;
	};

	/// Reads the weapon requirement of a spell. Works with the server and the client spell entry.
	/// @param spell The spell entry (itemclass(), itemsubclassmask(), attributes()).
	template<typename SpellEntry>
	WeaponRequirement GetWeaponRequirement(const SpellEntry& spell)
	{
		WeaponRequirement requirement;
		requirement.itemClass = static_cast<uint32>(spell.itemclass());
		requirement.subclassMask = spell.itemsubclassmask();
		requirement.requiresOffhandWeapon = spell.attributes_size() > 1 &&
			(spell.attributes(1) & spell_attributes_b::RequiresOffhandWeapon) != 0;
		return requirement;
	}

	/// Checks the equipped weapons against a requirement: item class 1 checks the main hand,
	///	item class 2 the off hand, RequiresOffhandWeapon demands a weapon in the off hand.
	/// @param requirement The requirement to check.
	/// @param mainHand The usable main hand item, or nullptr.
	/// @param offHand The usable off hand item, or nullptr.
	/// @return True if the requirement is met or not set.
	bool MeetsWeaponRequirement(const WeaponRequirement& requirement, const EquippedWeapon* mainHand, const EquippedWeapon* offHand);

	/// Gets the localization key of the tooltip line naming a requirement ("Requires: Spear").
	///	Known requirements: Spear, Two-Handed Weapon, dual wield, Shield; any other requirement
	///	reads "Requires: matching weapon".
	/// @param requirement The requirement to name.
	/// @return The localization key, or nullptr if the requirement is not set.
	const char* GetWeaponRequirementTextKey(const WeaponRequirement& requirement);
}

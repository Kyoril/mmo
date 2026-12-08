// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/spell.h"
#include "shared/proto_data/items.pb.h"
#include "shared/proto_data/spells.pb.h"

namespace mmo
{
	/// Checks whether a spell restricts the equipped weapons of its caster, either through an item
	/// class (itemclass() != 0) or through the RequiresOffhandWeapon attribute.
	/// @param spell The spell to inspect.
	/// @return True if MeetsWeaponRequirement can ever fail for this spell.
	bool HasWeaponRequirement(const proto::SpellEntry& spell);

	/// Checks the equipped items against a spell's weapon requirement.
	/// An item class of Weapon (1) checks the main hand, Armor (2, shields) checks the off hand;
	/// itemsubclassmask() selects the allowed subclasses (bit 1u << subclass, 0 = any subclass).
	/// RequiresOffhandWeapon additionally demands a Weapon class item in the off hand.
	/// @param spell The spell to check.
	/// @param mainHand The item in the main hand slot, or nullptr if the slot is empty or absent.
	/// @param offHand The item in the off hand slot, or nullptr if the slot is empty or absent.
	/// @return True if the requirement is met, or the spell has none.
	bool MeetsWeaponRequirement(const proto::SpellEntry& spell, const proto::ItemEntry* mainHand, const proto::ItemEntry* offHand);
}

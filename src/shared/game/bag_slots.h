// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "item.h"

namespace mmo
{
	/// Checks whether a bag slot of bag 255 is unlocked. The first bag slots of a character always are.
	/// @param subslot The slot of bag 255.
	/// @param extraBagSlotCount How many of the additional bag slots are unlocked.
	/// @param realmBagSlotCount How many of the realm bag slots are unlocked.
	/// @returns false for a locked slot, and for a slot that is neither a bag slot of the character nor a realm bag slot.
	constexpr bool IsBagSlotUnlocked(const uint8 subslot, const uint8 extraBagSlotCount, const uint8 realmBagSlotCount)
	{
		if (subslot >= player_extra_bag_slots::Start && subslot < player_extra_bag_slots::End)
		{
			return subslot - player_extra_bag_slots::Start < extraBagSlotCount;
		}

		if (subslot >= player_realm_bag_slots::Start && subslot < player_realm_bag_slots::End)
		{
			return subslot - player_realm_bag_slots::Start < realmBagSlotCount;
		}

		return subslot >= player_inventory_slots::Start && subslot < player_inventory_slots::End;
	}
}

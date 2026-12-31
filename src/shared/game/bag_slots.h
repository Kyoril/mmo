// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "item.h"

namespace mmo
{
	/// The kinds of bag slots that can be bought.
	namespace bag_slot_kind
	{
		enum Type : uint8
		{
			/// An additional bag slot of the character.
			Character,

			/// A realm bag slot, which the characters of an account share.
			Realm,

			/// Counter constant
			Count_
		};
	}

	/// The answers to the request for another bag slot.
	namespace buy_bag_slot_result
	{
		enum Type : uint8
		{
			/// The slot is paid and unlocked.
			Ok,

			/// There is no further slot of this kind.
			AllBought,

			/// The character cannot pay the price.
			NotEnoughMoney,

			/// The client expected another number of slots, for example because it asked twice.
			OutOfDate,

			/// The character is dead or not in the world.
			NotNow
		};
	}

	/// Gets the price of a bag slot.
	/// @param kind The kind of the slot.
	/// @param slotIndex Counts the bought slots of this kind from 0.
	/// @returns The price in copper, or 0 if there is no such slot.
	constexpr uint32 GetBagSlotPrice(const bag_slot_kind::Type kind, const uint8 slotIndex)
	{
		constexpr uint32 characterPrices[player_extra_bag_slots::Count_] =
		{
			5000,		// 50 silver
			20000,		// 2 gold
			100000,		// 10 gold
			250000		// 25 gold
		};

		constexpr uint32 realmPrices[player_realm_bag_slots::Count_] =
		{
			100000,		// 10 gold
			500000,		// 50 gold
			1000000,	// 100 gold
			2000000		// 200 gold
		};

		switch (kind)
		{
		case bag_slot_kind::Character:
			return slotIndex < player_extra_bag_slots::Count_ ? characterPrices[slotIndex] : 0;
		case bag_slot_kind::Realm:
			return slotIndex < player_realm_bag_slots::Count_ ? realmPrices[slotIndex] : 0;
		default:
			return 0;
		}
	}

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

	/// Checks whether an item may be shared by the characters of an account. This is the one rule for everything
	/// that enters a realm bag slot, or a bag in one.
	/// @param itemFlags The flags of the item instance (see item_flags).
	/// @param itemClass The class of the item entry.
	/// @returns Okay, or the reason why the item has to stay with its character.
	constexpr InventoryChangeFailure CanItemEnterRealmBag(const uint32 itemFlags, const uint32 itemClass)
	{
		// First, because quest items are bound as well when they are picked up.
		if (itemClass == QuestItemClass)
		{
			return inventory_change_failure::QuestItemInRealmBag;
		}

		if ((itemFlags & item_flags::Bound) != 0)
		{
			return inventory_change_failure::BoundItemInRealmBag;
		}

		return inventory_change_failure::Okay;
	}

	/// Checks whether a looted item goes into the realm bags if the player wants that (GamePlayerS::IsLootToRealmBags).
	/// @param entryFlags The flags of the item entry (see item_flags).
	/// @param bonding When the item is bound (see item_binding).
	/// @param itemClass The class of the item entry.
	/// @returns false for everything that may not enter a realm bag once it is picked up, and for conjured items, which do not last.
	constexpr bool IsLootedIntoRealmBags(const uint32 entryFlags, const uint32 bonding, const uint32 itemClass)
	{
		if ((entryFlags & item_flags::Conjured) != 0)
		{
			return false;
		}

		const uint32 itemFlags = bonding == item_binding::BindWhenPickedUp ? entryFlags | item_flags::Bound : entryFlags;
		return CanItemEnterRealmBag(itemFlags, itemClass) == inventory_change_failure::Okay;
	}
}

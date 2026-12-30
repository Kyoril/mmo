// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/inventory_fields.h"
#include "game/item.h"

#include <optional>

namespace mmo
{
	class GamePlayerC;

	/// Builds the absolute number of a slot.
	/// @param bag The bag slot, or player_inventory_slots::Bag_0 for the main bag.
	/// @param subslot The slot in that bag.
	constexpr uint16 MakeAbsoluteSlot(const uint8 bag, const uint8 subslot)
	{
		return static_cast<uint16>((bag << 8) | subslot);
	}

	/// Whether a slot of the main bag holds a bag whose content belongs to the inventory: the bags of the
	/// character, the bank bags and the realm bags.
	constexpr bool IsContainerSlot(const uint8 subslot)
	{
		return (subslot >= player_inventory_slots::Start && subslot < player_inventory_slots::End) ||
			(subslot >= player_bank_bag_slots::Start && subslot < player_bank_bag_slots::End) ||
			(subslot >= player_extra_bag_slots::Start && subslot < player_extra_bag_slots::End) ||
			(subslot >= player_realm_bag_slots::Start && subslot < player_realm_bag_slots::End);
	}

	/// Gets the guid of the item in an inventory slot.
	/// @param player Object with the replicated fields of a player.
	/// @param absoluteSlot The slot, with the bag in the upper byte.
	/// @param findBag Called with the guid of a bag, returns a pointer to the bag or nullptr.
	/// @returns The guid, or 0 if the slot is empty or unknown. The vendor's buyback slots count as unknown.
	template <class TPlayer, class TFindBag>
	uint64 GetItemGuidAtSlot(const TPlayer& player, const uint16 absoluteSlot, const TFindBag& findBag)
	{
		const uint8 bag = static_cast<uint8>(absoluteSlot >> 8);
		const uint8 subslot = static_cast<uint8>(absoluteSlot & 0xFF);

		if (bag == player_inventory_slots::Bag_0)
		{
			if (subslot >= player_buy_back_slots::Start && subslot < player_buy_back_slots::End)
			{
				return 0;
			}

			const uint32 field = GetInventorySlotField(subslot);
			return field != InvalidField ? player.template Get<uint64>(field) : 0;
		}

		if (!IsContainerSlot(bag))
		{
			return 0;
		}

		const uint64 bagGuid = player.template Get<uint64>(GetInventorySlotField(bag));
		if (bagGuid == 0)
		{
			return 0;
		}

		const auto bagItem = findBag(bagGuid);
		if (!bagItem || subslot >= bagItem->template Get<uint32>(object_fields::NumSlots))
		{
			return 0;
		}

		return bagItem->template Get<uint64>(object_fields::Slot_1 + subslot * 2);
	}

	/// Searches the items a character carries: the backpack, its bags and then the realm bags.
	/// @param player Object with the replicated fields of a player.
	/// @param findBag Called with the guid of a bag, returns a pointer to the bag or nullptr.
	/// @param matches Called with the guid of every item until it returns true.
	/// @returns The absolute slot of the first match.
	template <class TPlayer, class TFindBag, class TMatches>
	std::optional<uint16> FindCarriedItem(const TPlayer& player, const TFindBag& findBag, const TMatches& matches)
	{
		const auto isMatch = [&](const uint16 absoluteSlot)
		{
			const uint64 guid = GetItemGuidAtSlot(player, absoluteSlot, findBag);
			return guid != 0 && matches(guid);
		};

		for (uint8 subslot = player_inventory_pack_slots::Start; subslot < player_inventory_pack_slots::End; ++subslot)
		{
			if (const uint16 slot = MakeAbsoluteSlot(player_inventory_slots::Bag_0, subslot); isMatch(slot))
			{
				return slot;
			}
		}

		const auto searchBag = [&](const uint8 bag) -> std::optional<uint16>
		{
			const auto bagItem = findBag(player.template Get<uint64>(GetInventorySlotField(bag)));
			if (!bagItem)
			{
				return std::nullopt;
			}

			const uint32 numSlots = bagItem->template Get<uint32>(object_fields::NumSlots);
			for (uint32 subslot = 0; subslot < numSlots; ++subslot)
			{
				if (const uint16 slot = MakeAbsoluteSlot(bag, static_cast<uint8>(subslot)); isMatch(slot))
				{
					return slot;
				}
			}

			return std::nullopt;
		};

		for (const uint8 bag : CarriedBagSlots)
		{
			if (const auto slot = searchBag(bag))
			{
				return slot;
			}
		}

		for (uint8 bag = player_realm_bag_slots::Start; bag < player_realm_bag_slots::End; ++bag)
		{
			if (const auto slot = searchBag(bag))
			{
				return slot;
			}
		}

		return std::nullopt;
	}

	/// Gets the guid of the item in an inventory slot of a player, with the bags the client knows.
	/// @param player The player.
	/// @param absoluteSlot The slot, with the bag in the upper byte.
	/// @returns The guid, or 0 if the slot is empty or unknown.
	uint64 GetItemGuidAtSlot(const GamePlayerC& player, uint16 absoluteSlot);
}

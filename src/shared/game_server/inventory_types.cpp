// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "inventory_types.h"

namespace mmo
{
	namespace
	{
		/// Checks whether a slot of bag 255 holds the bags a character carries.
		constexpr bool IsCarriedBagSlot(const uint8 slot)
		{
			return (slot >= player_inventory_slots::Start && slot < player_inventory_slots::End) ||
			       (slot >= player_extra_bag_slots::Start && slot < player_extra_bag_slots::End);
		}

		/// Checks whether a slot of bag 255 is a realm bag slot.
		constexpr bool IsRealmBagSlot(const uint8 slot)
		{
			return slot >= player_realm_bag_slots::Start && slot < player_realm_bag_slots::End;
		}
	}

	InventorySlot InventorySlot::FromAbsolute(uint16 absolute)
	{
		return InventorySlot(absolute);
	}

	InventorySlot InventorySlot::FromRelative(uint8 bag, uint8 slot)
	{
		const uint16 absolute = (static_cast<uint16>(bag) << 8) | static_cast<uint16>(slot);
		return InventorySlot(absolute);
	}

	bool InventorySlot::IsEquipment() const noexcept
	{
		return (GetBag() == player_inventory_slots::Bag_0) &&
		       (GetSlot() < player_equipment_slots::End || IsGliderSlot(GetSlot()));
	}

	bool InventorySlot::IsBag() const noexcept
	{
		return IsCarriedBagSlot(GetBag());
	}

	bool InventorySlot::IsBagPack() const noexcept
	{
		return GetBag() == player_inventory_slots::Bag_0 && IsCarriedBagSlot(GetSlot());
	}

	bool InventorySlot::IsInventory() const noexcept
	{
		return (GetBag() == player_inventory_slots::Bag_0) && 
		       (GetSlot() >= player_inventory_pack_slots::Start) && 
		       (GetSlot() < player_inventory_pack_slots::End);
	}

	bool InventorySlot::IsBagBar() const noexcept
	{
		return GetBag() == player_inventory_slots::Bag_0 && IsCarriedBagSlot(GetSlot());
	}

	bool InventorySlot::IsBankItem() const noexcept
	{
		return (GetBag() == player_inventory_slots::Bag_0) &&
		       (GetSlot() >= player_bank_item_slots::Start) &&
		       (GetSlot() < player_bank_item_slots::End);
	}

	bool InventorySlot::IsBankBag() const noexcept
	{
		return (GetBag() == player_inventory_slots::Bag_0) &&
		       (GetSlot() >= player_bank_bag_slots::Start) &&
		       (GetSlot() < player_bank_bag_slots::End);
	}

	bool InventorySlot::IsBankBagContent() const noexcept
	{
		return (GetBag() >= player_bank_bag_slots::Start) &&
		       (GetBag() < player_bank_bag_slots::End);
	}

	bool InventorySlot::IsRealmBag() const noexcept
	{
		return GetBag() == player_inventory_slots::Bag_0 && IsRealmBagSlot(GetSlot());
	}

	bool InventorySlot::IsRealmBagContent() const noexcept
	{
		return IsRealmBagSlot(GetBag());
	}

	bool InventorySlot::IsBuyBack() const noexcept
	{
		return (GetSlot() >= player_buy_back_slots::Start) && 
		       (GetSlot() < player_buy_back_slots::End);
	}

	bool InventorySlot::IsCarried() const noexcept
	{
		return IsInventory() || IsBag();
	}

	bool InventorySlot::IsStorage() const noexcept
	{
		return IsCarried() || IsBankItem() || IsBankBagContent() || IsRealmBagContent();
	}

	bool InventorySlot::IsMovable() const noexcept
	{
		return IsStorage() || IsEquipment() || IsBagPack() || IsBankBag() || IsRealmBag();
	}
}

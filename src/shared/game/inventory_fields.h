// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/item.h"
#include "game/object_type_id.h"

namespace mmo
{
	/// Returned for slots without a field of the requested kind.
	constexpr uint32 InvalidField = 0xFFFFFFFF;

	/// @brief Gets the player field holding the item guid (two uint32) of a slot of bag 255.
	/// @param subslot Slot of bag 255: equipment, bag bar, pack, bank, bank bags, buyback, the glider slot,
	///	an additional bag slot or a realm bag slot.
	/// @return The field index, or InvalidField if the slot has no guid field.
	constexpr uint32 GetInventorySlotField(const uint8 subslot)
	{
		// Equipment, bag bar, pack, bank, bank bags and buyback are consecutive two-field blocks.
		if (subslot < player_buy_back_slots::End)
		{
			return object_fields::InvSlotHead + subslot * 2;
		}

		if (IsGliderSlot(subslot))
		{
			return object_fields::GliderSlot;
		}

		if (subslot >= player_extra_bag_slots::Start && subslot < player_extra_bag_slots::End)
		{
			return object_fields::ExtraBagSlot_1 + (subslot - player_extra_bag_slots::Start) * 2;
		}

		if (subslot >= player_realm_bag_slots::Start && subslot < player_realm_bag_slots::End)
		{
			return object_fields::RealmBagSlot_1 + (subslot - player_realm_bag_slots::Start) * 2;
		}

		return InvalidField;
	}

	/// @brief Checks whether a changed player field range touches the guid field of an equipped item
	///	or bag (equipment, all bag slots including realm bag slots, or the glider slot), so the UI must refresh the equipment.
	/// @param fieldIndex First changed field.
	/// @param fieldCount Number of changed fields.
	constexpr bool FieldRangeChangesEquipment(const uint32 fieldIndex, const uint32 fieldCount)
	{
		const uint32 last = fieldIndex + fieldCount - 1;
		const bool regular = fieldIndex < object_fields::PackSlot_1 && last >= object_fields::InvSlotHead;
		const bool glider = fieldIndex <= object_fields::GliderSlot + 1 && last >= object_fields::GliderSlot;
		const bool bags = fieldIndex < object_fields::ExtraBagSlotCount && last >= object_fields::ExtraBagSlot_1;
		return regular || glider || bags;
	}

	/// @brief Checks whether a changed player field range touches one of the numbers of bought bag slots.
	/// @param fieldIndex First changed field.
	/// @param fieldCount Number of changed fields.
	constexpr bool FieldRangeChangesBagSlotCount(const uint32 fieldIndex, const uint32 fieldCount)
	{
		return fieldIndex <= object_fields::RealmBagSlotCount && fieldIndex + fieldCount > object_fields::ExtraBagSlotCount;
	}

	/// Number of fields of one visible item block.
	constexpr uint32 VisibleItemFieldStride = object_fields::VisibleItem2_CREATOR - object_fields::VisibleItem1_CREATOR;

	/// @brief Gets the player field holding the item entry id of a worn slot, which other clients
	///	read to draw the item.
	/// @return The field index, or InvalidField if the slot is not visible on the character.
	constexpr uint32 GetVisibleItemField(const uint8 subslot)
	{
		if (subslot < player_equipment_slots::End)
		{
			return object_fields::VisibleItem1_0 + subslot * VisibleItemFieldStride;
		}

		if (IsGliderSlot(subslot))
		{
			return object_fields::VisibleGlider_0;
		}

		return InvalidField;
	}

	/// @brief Gets the player field holding the creator guid of a worn slot's item.
	/// @return The field index, or InvalidField if the slot is not visible on the character.
	constexpr uint32 GetVisibleItemCreatorField(const uint8 subslot)
	{
		if (subslot < player_equipment_slots::End)
		{
			return object_fields::VisibleItem1_CREATOR + subslot * VisibleItemFieldStride;
		}

		if (IsGliderSlot(subslot))
		{
			return object_fields::VisibleGlider_CREATOR;
		}

		return InvalidField;
	}
}

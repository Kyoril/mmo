// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "outfit_display.h"

namespace mmo
{
	namespace
	{
		const std::optional<ItemBoneAttachment>& SelectBone(const OutfitVariant& variant, const bool drawn)
		{
			const std::optional<ItemBoneAttachment>& wanted = drawn ? variant.boneDrawn : variant.boneSheath;
			if (wanted)
			{
				return wanted;
			}

			if (variant.boneDefault)
			{
				return variant.boneDefault;
			}

			// No default defined: use whichever state-specific bone exists so the item still attaches.
			return drawn ? variant.boneSheath : variant.boneDrawn;
		}

		/// Moves a main hand attachment to the other side of the body. The result mirrors the weapon
		/// across the body's YZ plane, given that weapon meshes are symmetric across their own YZ plane
		/// (the blade's thickness runs along X).
		void MirrorToOffHand(ItemBoneAttachment& attachment)
		{
			if (attachment.bone == "hand_r")
			{
				// The axes of hand_l are the mirrored axes of hand_r, all three negated.
				attachment.bone = "hand_l";
				attachment.offset = Vector3(-attachment.offset.x, -attachment.offset.y, -attachment.offset.z);
				attachment.rotation = attachment.rotation * Quaternion(0.0f, 1.0f, 0.0f, 0.0f);
				return;
			}

			// The weapon and hip sockets have the same orientation on both sides.
			if (attachment.bone == "Weapon_R")
			{
				attachment.bone = "Weapon_L";
			}
			else if (attachment.bone == "Hip_L")
			{
				attachment.bone = "Hip_R";
			}
			else if (attachment.bone == "Hip_R")
			{
				attachment.bone = "Hip_L";
			}
			else
			{
				return;
			}

			attachment.offset.x = -attachment.offset.x;
			attachment.rotation.y = -attachment.rotation.y;
			attachment.rotation.z = -attachment.rotation.z;
		}
	}

	ItemHand GetItemHandForSlot(const uint32 equipmentSlot)
	{
		return equipmentSlot == player_equipment_slots::Offhand ? item_hand::Off : item_hand::Main;
	}

	std::optional<ItemBoneAttachment> ResolveItemBoneAttachment(const OutfitVariant& variant, const bool drawn, const ItemHand hand)
	{
		std::optional<ItemBoneAttachment> attachment = SelectBone(variant, drawn);
		if (attachment && hand == item_hand::Off)
		{
			MirrorToOffHand(*attachment);
		}

		return attachment;
	}
}

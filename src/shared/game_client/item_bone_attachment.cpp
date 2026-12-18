// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "item_bone_attachment.h"

#include "game/item.h"
#include "shared/client_data/proto_client/item_display.pb.h"

namespace mmo
{
	namespace
	{
		const proto_client::ItemDisplayBoneAttachment* SelectBone(const proto_client::ItemDisplayVariant& variant, const bool drawn)
		{
			if (drawn && variant.has_attached_bone_drawn())
			{
				return &variant.attached_bone_drawn();
			}

			if (!drawn && variant.has_attached_bone_sheath())
			{
				return &variant.attached_bone_sheath();
			}

			if (variant.has_attached_bone_default())
			{
				return &variant.attached_bone_default();
			}

			// No default defined: use whichever state-specific bone exists so the item still attaches.
			if (variant.has_attached_bone_drawn())
			{
				return &variant.attached_bone_drawn();
			}

			if (variant.has_attached_bone_sheath())
			{
				return &variant.attached_bone_sheath();
			}

			return nullptr;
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

	std::optional<ItemBoneAttachment> ResolveItemBoneAttachment(const proto_client::ItemDisplayVariant& variant, const bool drawn, const ItemHand hand)
	{
		const proto_client::ItemDisplayBoneAttachment* bone = SelectBone(variant, drawn);
		if (!bone)
		{
			return std::nullopt;
		}

		ItemBoneAttachment attachment;
		attachment.bone = bone->bone_name();
		attachment.offset = Vector3(bone->offset_x(), bone->offset_y(), bone->offset_z());
		attachment.rotation = Quaternion(bone->rotation_w(), bone->rotation_x(), bone->rotation_y(), bone->rotation_z());
		attachment.scale = Vector3(bone->scale_x(), bone->scale_y(), bone->scale_z());

		if (hand == item_hand::Off)
		{
			MirrorToOffHand(attachment);
		}

		return attachment;
	}
}

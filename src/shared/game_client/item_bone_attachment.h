// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/quaternion.h"
#include "math/vector3.h"

#include <optional>

namespace mmo
{
	namespace proto_client
	{
		class ItemDisplayVariant;
	}

	namespace item_hand
	{
		/// The hand an item is worn in. Item displays are authored for the main hand.
		enum Type : uint8
		{
			/// The main hand, and every slot which is not a hand at all.
			Main,

			/// The off hand: weapons are mirrored to the left hand and the right hip.
			Off
		};
	}

	typedef item_hand::Type ItemHand;

	/// Returns the hand an item in the given equipment slot is worn in.
	/// @param equipmentSlot The slot index, see player_equipment_slots.
	[[nodiscard]] ItemHand GetItemHandForSlot(uint32 equipmentSlot);

	/// @brief The bone an item mesh is attached to, and its transform relative to that bone.
	struct ItemBoneAttachment
	{
		/// Name of the bone.
		String bone;

		/// Offset from the bone, in bone space.
		Vector3 offset{ Vector3::Zero };

		/// Rotation relative to the bone.
		Quaternion rotation{ Quaternion::Identity };

		/// Scale of the attachment.
		Vector3 scale{ Vector3::UnitScale };
	};

	/// Resolves the attachment to use for a variant given the current draw state, falling back to
	/// the default attachment when a state specific one is not defined.
	///
	/// Weapon displays only describe the main hand. For the off hand, attachments to the right hand
	/// or to a hip are mirrored to the other side of the body. Every other attachment (a shield on
	/// the forearm, a staff on the back) is the same for both hands.
	/// @param variant The display variant to pick a bone attachment from.
	/// @param drawn Whether the weapon is currently drawn.
	/// @param hand The hand the item is worn in.
	/// @return The attachment to use, or nothing if the variant does not define any.
	[[nodiscard]] std::optional<ItemBoneAttachment> ResolveItemBoneAttachment(const proto_client::ItemDisplayVariant& variant, bool drawn, ItemHand hand);
}

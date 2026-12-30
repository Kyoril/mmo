// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/item.h"
#include "math/quaternion.h"
#include "math/vector3.h"

#include <optional>
#include <utility>
#include <vector>

namespace mmo
{
	/// Shirts and chest armor replace the same torso mesh. The outer garment takes precedence.
	[[nodiscard]] constexpr bool ShouldShowEquipmentSlot(const uint32 slot, const bool hasChestArmor)
	{
		return slot != player_equipment_slots::Body || !hasChestArmor;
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

	/// @brief A material composited onto a layer slot of a sub entity's material, see ApplyMaterialLayer.
	struct OutfitMaterialLayer
	{
		/// Sub entity whose material receives the layer.
		String subEntity;

		/// Name of the layer slot.
		String layer;

		/// File of the material that fills the slot.
		String material;
	};

	/// @brief What an item display changes on the models it is meant for.
	struct OutfitVariant
	{
		/// The model the variant is meant for, 0 for all. See ItemDisplayVariantAppliesToModel.
		uint32 model{ 0 };

		/// Sub entities to hide, by name and by tag of their sub mesh.
		std::vector<String> hiddenByName;
		std::vector<String> hiddenByTag;

		/// Sub entities to show, by name and by tag of their sub mesh. Applied after the hidden ones.
		std::vector<String> shownByName;
		std::vector<String> shownByTag;

		/// Sub entity name and the file of the material it gets.
		std::vector<std::pair<String, String>> materialOverrides;

		/// Layers, applied after the overrides.
		std::vector<OutfitMaterialLayer> materialLayers;

		/// File of a mesh to attach, empty for none.
		String mesh;

		/// Where the mesh is attached: always, while weapons are drawn, and while they are not.
		std::optional<ItemBoneAttachment> boneDefault;
		std::optional<ItemBoneAttachment> boneDrawn;
		std::optional<ItemBoneAttachment> boneSheath;
	};

	/// @brief An item display as plain values. The client and the editor have the same schema as different types.
	struct OutfitDisplay
	{
		std::vector<OutfitVariant> variants;
	};

	/// @brief Reads a variant of either schema.
	template <class Variant>
	[[nodiscard]] OutfitVariant ToOutfitVariant(const Variant& source)
	{
		const auto toBone = [](const auto& bone)
		{
			return ItemBoneAttachment{
				bone.bone_name(),
				Vector3(bone.offset_x(), bone.offset_y(), bone.offset_z()),
				Quaternion(bone.rotation_w(), bone.rotation_x(), bone.rotation_y(), bone.rotation_z()),
				Vector3(bone.scale_x(), bone.scale_y(), bone.scale_z()) };
		};

		OutfitVariant variant;
		variant.model = source.model();
		variant.hiddenByName.assign(source.hidden_by_name().begin(), source.hidden_by_name().end());
		variant.hiddenByTag.assign(source.hidden_by_tag().begin(), source.hidden_by_tag().end());
		variant.shownByName.assign(source.shown_by_name().begin(), source.shown_by_name().end());
		variant.shownByTag.assign(source.shown_by_tag().begin(), source.shown_by_tag().end());
		for (const auto& [subEntity, material] : source.material_overrides())
		{
			variant.materialOverrides.emplace_back(subEntity, material);
		}
		for (const auto& layer : source.material_layers())
		{
			variant.materialLayers.push_back({ layer.sub_entity(), layer.layer(), layer.material() });
		}
		variant.mesh = source.mesh();
		if (source.has_attached_bone_default())
		{
			variant.boneDefault = toBone(source.attached_bone_default());
		}
		if (source.has_attached_bone_drawn())
		{
			variant.boneDrawn = toBone(source.attached_bone_drawn());
		}
		if (source.has_attached_bone_sheath())
		{
			variant.boneSheath = toBone(source.attached_bone_sheath());
		}
		return variant;
	}

	/// @brief Reads an item display entry of either schema.
	template <class Entry>
	[[nodiscard]] OutfitDisplay ToOutfitDisplay(const Entry& source)
	{
		OutfitDisplay display;
		display.variants.reserve(source.variants_size());
		for (const auto& variant : source.variants())
		{
			display.variants.push_back(ToOutfitVariant(variant));
		}
		return display;
	}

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
	[[nodiscard]] std::optional<ItemBoneAttachment> ResolveItemBoneAttachment(const OutfitVariant& variant, bool drawn, ItemHand hand);
}

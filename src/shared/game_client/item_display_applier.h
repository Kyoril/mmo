// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/item.h"
#include "item_bone_attachment.h"

#include <map>
#include <vector>

namespace mmo
{
	/// Shirts and chest armor replace the same torso mesh. The outer garment takes precedence.
	[[nodiscard]] constexpr bool ShouldShowEquipmentSlot(uint32 slot, bool hasChestArmor)
	{
		return slot != player_equipment_slots::Body || !hasChestArmor;
	}

	/// @brief Resolves the mesh file a model data entry renders (the base mesh of customizable
	///	models). Empty for unknown models. Used to match item display variants to models.
	String ResolveModelMeshFile(uint32 modelId);

	namespace proto_client
	{
		class ItemDisplayEntry;
		class ItemDisplayVariant;
	}

	class Entity;
	class Scene;
	class TagPoint;

	/// A mesh which was attached to a character entity because of an equipped item's display data.
	struct ItemDisplayAttachment
	{
		/// The entity which was created for the attached mesh.
		Entity* entity{ nullptr };

		/// The tag point the entity is attached to.
		TagPoint* attachment{ nullptr };

		/// The display variant this attachment was created from. Used to re-resolve the correct
		/// bone (drawn vs. sheathed) when the combat state changes.
		const proto_client::ItemDisplayVariant* variant{ nullptr };
	};

	/// Identifies an attachment on a character entity. The hand is part of it because both hands can
	/// hold the same weapon.
	struct ItemDisplayAttachmentKey
	{
		/// The item display which created the attachment.
		uint32 displayId{ 0 };

		/// The hand the item is worn in.
		ItemHand hand{ item_hand::Main };

		/// Orders keys by display id, then by hand.
		auto operator<=>(const ItemDisplayAttachmentKey&) const = default;
	};

	/// Maps an item display and hand to the attachment it created on a character entity.
	using ItemDisplayAttachmentMap = std::map<ItemDisplayAttachmentKey, ItemDisplayAttachment>;

	/// Applies the visual effects of a single item display entry to a character entity: sub entity
	/// visibility changes, sub entity material overrides, material layers and attached meshes.
	/// @param scene The scene the character entity lives in. Attachment entities are created here.
	/// @param entity The character entity to apply the display data to.
	/// @param modelDisplayId The display id of the character model. Variants are filtered by it: a
	///	       variant applies to its own model id and to every model rendering the same mesh.
	/// @param itemDisplayId The id of the item display entry, used in the attachment map key.
	/// @param display The item display entry to apply.
	/// @param weaponsDrawn Whether the character currently has its weapons drawn.
	/// @param hand The hand the item is worn in. item_hand::Main for everything but the off hand slot.
	/// @param attachments Receives created attachments. An item display which already has an entry
	///	       for the same hand here does not create a second attachment mesh.
	void ApplyItemDisplay(Scene& scene, Entity& entity, uint32 modelDisplayId, uint32 itemDisplayId,
		const proto_client::ItemDisplayEntry& display, bool weaponsDrawn, ItemHand hand, ItemDisplayAttachmentMap& attachments);

	/// Appends the mesh and material files every variant of an item display entry can use, for reading
	/// them ahead of ApplyItemDisplay. Variants are not filtered by model: matching one needs the model's
	/// avatar definition loaded, which is what reading ahead avoids doing on the main thread.
	/// @param display The item display entry.
	/// @param outFiles Receives the file names. May contain duplicates.
	void CollectItemDisplayFiles(const proto_client::ItemDisplayEntry& display, std::vector<String>& outFiles);

	/// Detaches and destroys every attachment mesh in the given map and clears the map.
	/// @param scene The scene the attachment entities were created in.
	/// @param entity The character entity the attachments are attached to.
	/// @param attachments The attachments to remove.
	void ClearItemDisplayAttachments(Scene& scene, Entity& entity, ItemDisplayAttachmentMap& attachments);

	/// Re-attaches every weapon attachment to the bone which matches the given draw state.
	/// Attachments which only define a default bone (armor) are left untouched.
	/// @param entity The character entity the attachments are attached to.
	/// @param attachments The attachments to update.
	/// @param weaponsDrawn Whether the character currently has its weapons drawn.
	void RefreshItemDisplayAttachmentBones(Entity& entity, ItemDisplayAttachmentMap& attachments, bool weaponsDrawn);
}

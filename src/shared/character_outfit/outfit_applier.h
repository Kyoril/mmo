// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/item_display_model_match.h"
#include "outfit_display.h"

#include <map>

namespace mmo
{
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
		OutfitVariant variant;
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

	/// @brief The mesh file a model data entry renders: the base mesh of customizable models, otherwise the model's file.
	/// @param modelFlags The flags of the entry, see model_data_flags.
	/// @param modelFile The file of the entry.
	/// @return Empty if the file of a customizable model cannot be loaded.
	[[nodiscard]] String GetRenderedMeshFile(uint32 modelFlags, const String& modelFile);

	/// Applies the visual effects of a single item display to a character entity: sub entity visibility changes, sub
	/// entity material overrides, material layers and attached meshes. Apply the customization first, so that a helmet
	/// can hide the chosen hair style.
	/// @param scene The scene the character entity lives in. Attachment entities are created here.
	/// @param entity The character entity to apply the display to.
	/// @param modelId The id of the character's model. A variant applies to its own model and to every model rendering
	///	       the same mesh.
	/// @param displayId The id of the item display, used in the attachment map key.
	/// @param display The item display to apply.
	/// @param weaponsDrawn Whether the character currently has its weapons drawn.
	/// @param hand The hand the item is worn in. item_hand::Main for everything but the off hand slot.
	/// @param resolveMesh Finds the mesh a model renders.
	/// @param attachments Receives created attachments. An item display which already has an entry
	///	       for the same hand here does not create a second attachment mesh.
	void ApplyOutfitDisplay(Scene& scene, Entity& entity, uint32 modelId, uint32 displayId, const OutfitDisplay& display,
		bool weaponsDrawn, ItemHand hand, const ModelMeshResolver& resolveMesh, ItemDisplayAttachmentMap& attachments);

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

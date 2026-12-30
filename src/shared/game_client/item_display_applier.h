// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "character_outfit/outfit_applier.h"

#include <vector>

namespace mmo
{
	/// @brief Resolves the mesh file a model data entry renders (the base mesh of customizable
	///	models). Empty for unknown models. Used to match item display variants to models.
	String ResolveModelMeshFile(uint32 modelId);

	namespace proto_client
	{
		class ItemDisplayEntry;
	}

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
}

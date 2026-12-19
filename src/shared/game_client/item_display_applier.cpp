// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "item_display_applier.h"

#include "game/item_display_model_match.h"
#include "object_mgr.h"
#include "game/character_customization/avatar_definition_mgr.h"
#include "game/character_customization/customizable_avatar_definition.h"
#include "scene_graph/entity.h"
#include "scene_graph/material_layer.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/scene.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/sub_entity.h"
#include "scene_graph/sub_mesh.h"
#include "scene_graph/tag_point.h"
#include "shared/client_data/proto_client/item_display.pb.h"
#include "shared/client_data/proto_client/model_data.pb.h"

namespace mmo
{
	namespace
	{
		/// Attaches an item's mesh to the bone its attachment names.
		TagPoint* AttachItemToBone(Entity& entity, Entity& item, const ItemBoneAttachment& bone)
		{
			TagPoint* tagPoint = entity.AttachObjectToBone(bone.bone, item, bone.rotation, bone.offset);
			if (tagPoint)
			{
				tagPoint->SetScale(bone.scale);
			}

			return tagPoint;
		}

		/// Resolves the mesh file a model data entry renders, see ModelMeshResolver.
		String ResolveModelMesh(const uint32 modelId)
		{
			const proto_client::ModelDataEntry* model = ObjectMgr::GetModelData(modelId);
			if (!model)
			{
				return String();
			}

			if ((model->flags() & model_data_flags::IsCustomizable) == 0)
			{
				return model->filename();
			}

			const auto definition = AvatarDefinitionManager::Get().Load(model->filename());
			return definition ? definition->GetBaseMesh() : String();
		}

		/// Changes the visibility of every sub entity whose sub mesh carries the given tag.
		void SetSubEntityVisibilityByTag(Entity& entity, const String& tag, const bool visible)
		{
			for (uint32 i = 0; i < entity.GetNumSubEntities(); ++i)
			{
				SubMesh& subMesh = entity.GetMesh()->GetSubMesh(static_cast<uint16>(i));
				if (!subMesh.HasTag(tag))
				{
					continue;
				}

				SubEntity* subEntity = entity.GetSubEntity(static_cast<uint16>(i));
				ASSERT(subEntity);
				subEntity->SetVisible(visible);
			}
		}

		/// Applies a single matching display variant to the given character entity.
		void ApplyItemDisplayVariant(Scene& scene, Entity& entity, const uint32 itemDisplayId,
			const proto_client::ItemDisplayVariant& variant, const bool weaponsDrawn, const ItemHand hand, ItemDisplayAttachmentMap& attachments)
		{
			for (const auto& subEntityName : variant.hidden_by_name())
			{
				if (SubEntity* sub = entity.GetSubEntity(subEntityName))
				{
					sub->SetVisible(false);
				}
			}

			for (const auto& tag : variant.hidden_by_tag())
			{
				SetSubEntityVisibilityByTag(entity, tag, false);
			}

			for (const auto& subEntityName : variant.shown_by_name())
			{
				if (SubEntity* sub = entity.GetSubEntity(subEntityName))
				{
					sub->SetVisible(true);
				}
			}

			for (const auto& tag : variant.shown_by_tag())
			{
				SetSubEntityVisibilityByTag(entity, tag, true);
			}

			for (const auto& materialOverride : variant.material_overrides())
			{
				SubEntity* sub = entity.GetSubEntity(materialOverride.first);
				if (!sub)
				{
					continue;
				}

				if (MaterialPtr material = MaterialManager::Get().Load(materialOverride.second))
				{
					sub->SetMaterial(material);
				}
			}

			// After the overrides, so a layer composites onto whatever material the sub entity ends up with.
			for (const auto& layer : variant.material_layers())
			{
				if (MaterialPtr material = MaterialManager::Get().Load(layer.material()))
				{
					ApplyMaterialLayer(entity, layer.sub_entity(), layer.layer(), material);
				}
			}

			// Do we already have that item display attached to this hand?
			const ItemDisplayAttachmentKey key{ itemDisplayId, hand };
			if (attachments.contains(key))
			{
				return;
			}

			if (!variant.has_mesh() || variant.mesh().empty())
			{
				return;
			}

			if (!entity.HasSkeleton())
			{
				return;
			}

			// Pick the bone for the current draw state (drawn while in combat, sheathed otherwise).
			// Weapons define both; armor only defines the default bone.
			const std::optional<ItemBoneAttachment> bone = ResolveItemBoneAttachment(variant, weaponsDrawn, hand);
			if (!bone || !entity.GetSkeleton()->HasBone(bone->bone))
			{
				return;
			}

			ItemDisplayAttachment attachment;
			attachment.variant = &variant;
			attachment.entity = scene.CreateEntity(entity.GetName() + "_ITEM_" + std::to_string(itemDisplayId) + (hand == item_hand::Off ? "_OFFHAND" : ""), variant.mesh());
			// Worn and wielded items never block movement, whatever collision their mesh carries.
			attachment.entity->SetCollisionEnabled(false);
			attachment.attachment = AttachItemToBone(entity, *attachment.entity, *bone);
			attachments[key] = attachment;
		}
	}

	void ApplyItemDisplay(Scene& scene, Entity& entity, const uint32 modelDisplayId, const uint32 itemDisplayId,
		const proto_client::ItemDisplayEntry& display, const bool weaponsDrawn, const ItemHand hand, ItemDisplayAttachmentMap& attachments)
	{
		for (const auto& variant : display.variants())
		{
			// Does this variant affect the character model we are applying to?
			if (!ItemDisplayVariantAppliesToModel(variant.model(), modelDisplayId, &ResolveModelMesh))
			{
				continue;
			}

			ApplyItemDisplayVariant(scene, entity, itemDisplayId, variant, weaponsDrawn, hand, attachments);
		}
	}

	void CollectItemDisplayFiles(const proto_client::ItemDisplayEntry& display, std::vector<String>& outFiles)
	{
		for (const auto& variant : display.variants())
		{
			if (!variant.mesh().empty())
			{
				outFiles.push_back(variant.mesh());
			}

			for (const auto& [subEntity, material] : variant.material_overrides())
			{
				outFiles.push_back(material);
			}

			for (const auto& layer : variant.material_layers())
			{
				outFiles.push_back(layer.material());
			}
		}
	}

	void ClearItemDisplayAttachments(Scene& scene, Entity& entity, ItemDisplayAttachmentMap& attachments)
	{
		for (const auto& [key, attachment] : attachments)
		{
			if (!attachment.entity)
			{
				continue;
			}

			entity.DetachObjectFromBone(attachment.entity->GetName());
			scene.DestroyEntity(*attachment.entity);
		}

		attachments.clear();
	}

	void RefreshItemDisplayAttachmentBones(Entity& entity, ItemDisplayAttachmentMap& attachments, const bool weaponsDrawn)
	{
		if (!entity.HasSkeleton())
		{
			return;
		}

		for (auto& [key, attachment] : attachments)
		{
			if (!attachment.variant || !attachment.entity)
			{
				continue;
			}

			// Only items that define a drawn or sheathed bone (i.e. weapons) move between states.
			if (!attachment.variant->has_attached_bone_drawn() && !attachment.variant->has_attached_bone_sheath())
			{
				continue;
			}

			const std::optional<ItemBoneAttachment> bone = ResolveItemBoneAttachment(*attachment.variant, weaponsDrawn, key.hand);
			if (!bone || !entity.GetSkeleton()->HasBone(bone->bone))
			{
				continue;
			}

			// Re-attach the existing entity to the bone for the new draw state.
			entity.DetachObjectFromBone(attachment.entity->GetName());
			attachment.attachment = AttachItemToBone(entity, *attachment.entity, *bone);
		}
	}

	String ResolveModelMeshFile(const uint32 modelId)
	{
		return ResolveModelMesh(modelId);
	}
}

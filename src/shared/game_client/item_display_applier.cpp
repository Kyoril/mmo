// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "item_display_applier.h"

#include "object_mgr.h"
#include "shared/client_data/proto_client/item_display.pb.h"
#include "shared/client_data/proto_client/model_data.pb.h"

namespace mmo
{
	String ResolveModelMeshFile(const uint32 modelId)
	{
		const proto_client::ModelDataEntry* model = ObjectMgr::GetModelData(modelId);
		return model ? GetRenderedMeshFile(model->flags(), model->filename()) : String();
	}

	void ApplyItemDisplay(Scene& scene, Entity& entity, const uint32 modelDisplayId, const uint32 itemDisplayId,
		const proto_client::ItemDisplayEntry& display, const bool weaponsDrawn, const ItemHand hand, ItemDisplayAttachmentMap& attachments)
	{
		ApplyOutfitDisplay(scene, entity, modelDisplayId, itemDisplayId, ToOutfitDisplay(display), weaponsDrawn, hand,
			&ResolveModelMeshFile, attachments);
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
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_reach_job.h"

#include "assets/asset_registry.h"
#include "binary_io/reader.h"
#include "binary_io/stream_sink.h"
#include "binary_io/stream_source.h"
#include "binary_io/writer.h"
#include "game_common/placement_reach.h"
#include "game_common/world_entity_loader.h"
#include "log/default_log_levels.h"
#include "math/placement_bounds.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_bounds.h"
#include "scene_graph/world_model_manager.h"

namespace mmo
{
	AABB GetWorldModelPlacementBounds(const String& worldModel, const Vector3& position, const Quaternion& rotation, const Vector3& scale)
	{
		// The manager keeps the models, so the plain pointers stay valid
		const AABB localBounds = GetWorldModelBounds(worldModel, [](const String& path) -> const WorldModel* { return WorldModelManager::Get().Load(path).get(); });
		return TransformPlacementBounds(localBounds, position, rotation, scale);
	}

	bool SavePlacementReachIndex(const String& worldDirectory, const PlacementReachIndex& index)
	{
		const String fileName = PlacementReachIndex::GetFileName(worldDirectory);
		if (index.GetPlacements().empty())
		{
			return !AssetRegistry::HasFile(fileName) || AssetRegistry::RemoveFile(fileName);
		}

		const std::unique_ptr<std::ostream> file = AssetRegistry::CreateNewFile(fileName);
		if (!file)
		{
			ELOG("Failed to write file " << fileName);
			return false;
		}

		io::StreamSink sink{ *file };
		io::Writer writer{ sink };
		index.Write(writer);
		sink.Flush();
		return true;
	}

	bool BakePlacementReach(const String& worldDirectory)
	{
		PlacementReachIndex index;
		bool complete = true;
		size_t worldModels = 0;

		const std::vector<String> files = AssetRegistry::ListFiles(worldDirectory + "/Entities", ".wobj");
		for (const String& fileName : files)
		{
			const std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(fileName);
			if (!file)
			{
				ELOG("Failed to open file " << fileName);
				complete = false;
				continue;
			}

			io::StreamSource source{ *file };
			io::Reader reader{ source };
			WorldEntityLoader loader;
			if (!loader.Read(reader))
			{
				ELOG("Failed to read file " << fileName);
				complete = false;
				continue;
			}

			const WorldEntityLoader::MapEntity& entity = loader.GetEntity();
			if (entity.entityType != WorldEntityType::WorldModel)
			{
				continue;
			}

			++worldModels;
			const AABB bounds = GetWorldModelPlacementBounds(entity.meshName, entity.position, entity.rotation, entity.scale);
			if (bounds.IsNull())
			{
				ELOG("No bounds for " << entity.meshName << " (" << fileName << ")");
				complete = false;
				continue;
			}

			if (index.Update(entity.uniqueId, entity.position, bounds))
			{
				const PageRect& pages = index.Find(entity.uniqueId)->pages;
				ILOG(entity.meshName << " (" << entity.uniqueId << ") stands on pages " << static_cast<uint32>(pages.minX) << "-" << static_cast<uint32>(pages.maxX)
					<< " / " << static_cast<uint32>(pages.minZ) << "-" << static_cast<uint32>(pages.maxZ));
			}
		}

		if (files.empty())
		{
			ELOG("No placements in " << worldDirectory);
			return false;
		}

		// Also written if some are missing: those cannot be loaded, and the others may have moved
		ILOG(index.GetPlacements().size() << " of " << worldModels << " world models reach far over their page");
		return SavePlacementReachIndex(worldDirectory, index) && complete;
	}
}

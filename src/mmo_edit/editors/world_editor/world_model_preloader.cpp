// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_model_preloader.h"

#include "scene_graph/mesh_manager.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_instance.h"

namespace mmo
{
	WorldModelPreloader::WorldModelPreloader(const String& modelPath, const std::vector<String>& kitPaths)
		: m_rootPath(modelPath)
		, m_pendingModels({ modelPath })
		, m_knownModels({ modelPath })
		, m_pendingKits(kitPaths)
	{
	}

	void WorldModelPreloader::QueueMeshes(const std::vector<String>& meshPaths)
	{
		for (const String& path : meshPaths)
		{
			if (m_knownMeshes.insert(path).second)
			{
				m_pendingMeshes.push_back(path);
			}
		}
	}

	bool WorldModelPreloader::Step()
	{
		if (!m_pendingModels.empty())
		{
			const String path = std::move(m_pendingModels.back());
			m_pendingModels.pop_back();

			// A missing model is reported by the manager, and once more when the instance is created.
			if (WorldModelPtr model = WorldModelManager::Get().Load(path))
			{
				std::vector<String> meshPaths;
				WorldModelInstance::CollectMeshDependencies(*model, meshPaths);
				QueueMeshes(meshPaths);

				for (const WorldModelChildRef& childRef : model->GetChildRefs())
				{
					if (childRef.visible && !childRef.wmoPath.empty() && m_knownModels.insert(childRef.wmoPath).second)
					{
						m_pendingModels.push_back(childRef.wmoPath);
					}
				}

				if (path == m_rootPath)
				{
					m_root = model;
				}
				m_models.push_back(std::move(model));
			}
			return false;
		}

		if (!m_pendingKits.empty())
		{
			const String path = std::move(m_pendingKits.back());
			m_pendingKits.pop_back();

			if (PropKitPtr kit = PropKitManager::Get().Load(path))
			{
				std::vector<String> meshPaths;
				for (const WorldModelMeshRef& prop : kit->props)
				{
					if (prop.visible && !prop.meshPath.empty())
					{
						meshPaths.push_back(prop.meshPath);
					}
				}
				QueueMeshes(meshPaths);
				m_kits.push_back(std::move(kit));
			}
			return false;
		}

		if (!m_pendingMeshes.empty())
		{
			// Meshes already in the cache cost nothing, so a step goes on until one actually loads.
			while (!m_pendingMeshes.empty())
			{
				const String path = std::move(m_pendingMeshes.back());
				m_pendingMeshes.pop_back();

				const bool cached = MeshManager::Get().Find(path) != nullptr;
				MeshManager::Get().Load(path);
				if (!cached)
				{
					break;
				}
			}
			return false;
		}

		if (m_nextMerge < m_models.size())
		{
			if (auto merged = WorldModelInstance::PrewarmMergedGeometry(m_models[m_nextMerge], 1))
			{
				m_mergedGeometry.push_back(std::move(merged));
				++m_nextMerge;
			}
			return false;
		}

		if (m_root && !m_clustersMerged)
		{
			if (auto clusters = WorldModelInstance::PrewarmClusterGeometry(m_root, 1))
			{
				m_mergedGeometry.push_back(std::move(clusters));
				m_clustersMerged = true;
			}
			return false;
		}

		return true;
	}
}

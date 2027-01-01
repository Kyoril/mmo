// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "scene_graph/prop_kit_manager.h"
#include "scene_graph/world_model_manager.h"

#include <memory>
#include <set>
#include <vector>

namespace mmo
{
	/// @brief Loads everything a placed world model needs in small steps, so that creating its instance afterwards only
	///        creates entities. A town loaded at once would stop the editor for seconds.
	/// @details Loads the world model and its child models, its prop kits, their meshes, and merges the geometry group by
	///          group, the same way the client streams its world models.
	class WorldModelPreloader final
	{
	public:
		/// @param modelPath Asset path of the placed world model.
		/// @param kitPaths Asset paths of the placement's prop kits.
		WorldModelPreloader(const String& modelPath, const std::vector<String>& kitPaths);

	public:
		/// @brief Does one step of the work. Main thread only.
		/// @return True once everything is loaded. Keep the preloader until the instance exists: it holds the geometry.
		bool Step();

	private:
		void QueueMeshes(const std::vector<String>& meshPaths);

	private:
		/// Path of the placed world model.
		String m_rootPath;
		std::vector<String> m_pendingModels;
		std::set<String> m_knownModels;
		std::vector<String> m_pendingKits;
		std::vector<String> m_pendingMeshes;
		std::set<String> m_knownMeshes;

		/// The placed world model, null if it is missing.
		WorldModelPtr m_root;
		/// Loaded world models waiting for their merged geometry.
		std::vector<WorldModelPtr> m_models;
		size_t m_nextMerge = 0;
		bool m_clustersMerged = false;

		std::vector<PropKitPtr> m_kits;
		std::vector<std::shared_ptr<const void>> m_mergedGeometry;
	};
}

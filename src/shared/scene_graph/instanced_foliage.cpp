// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "instanced_foliage.h"

#include "scene.h"
#include "scene_node.h"
#include "mesh_manager.h"
#include "sub_mesh.h"
#include "graphics/graphics_device.h"
#include "math/ray.h"
#include "math/aabb.h"
#include "log/default_log_levels.h"
#include "assets/asset_registry.h"
#include "base/profiler.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

namespace mmo
{
	InstancedFoliage::InstancedFoliage(Scene& scene, GraphicsDevice& device, const float chunkSize)
		: m_scene(scene)
		, m_device(device)
		, m_chunkSize(chunkSize > 0.0f ? chunkSize : 1.0f)
	{
		// No fixed name: a scene can hold several of these (the minimap baker adds its own next to the one of the
		// open world), and a second node of the same name would destroy the first one.
		m_rootNode = m_scene.GetRootSceneNode().CreateChildSceneNode();
	}

	InstancedFoliage::~InstancedFoliage()
	{
		Clear();

		if (m_rootNode)
		{
			m_scene.DestroySceneNode(*m_rootNode);
			m_rootNode = nullptr;
		}
	}

	void InstancedFoliage::SetCastShadows(const bool castShadows)
	{
		m_castShadows = castShadows;

		// Existing chunks read their shadow flag from the shared layer, so updating the layer
		// settings is enough to affect already-built chunks as well as future ones.
		for (auto& [key, layer] : m_layers)
		{
			layer->GetSettings().castShadows = castShadows;
		}
	}

	InstancedFoliage::CellCoord InstancedFoliage::ToCell(const Vector3& position) const
	{
		return CellCoord{
			static_cast<int32>(std::floor(position.x / m_chunkSize)),
			static_cast<int32>(std::floor(position.z / m_chunkSize))
		};
	}

	bool InstancedFoliage::AddInstance(const InstancedFoliageInstance& instance)
	{
		if (m_unloadingPages.contains(instance.pageIndex))
		{
			// The page is back before its old trees were gone
			RemoveUnloaded(std::numeric_limits<size_t>::max());
		}

		if (instance.uniqueId == 0 || m_instances.find(instance.uniqueId) != m_instances.end())
		{
			return false;
		}

		const CellCoord cell = ToCell(instance.position);

		Record record;
		record.instance = instance;
		record.cell = cell;
		m_instances.emplace(instance.uniqueId, std::move(record));
		m_pageInstances[instance.pageIndex].push_back(instance.uniqueId);

		Cell& cellData = GetOrCreateCell(cell);
		cellData.instanceIds.insert(instance.uniqueId);

		m_dirtyCells.insert(cell);
		return true;
	}

	bool InstancedFoliage::RemoveInstance(const uint64 uniqueId)
	{
		const auto it = m_instances.find(uniqueId);
		if (it == m_instances.end())
		{
			return false;
		}

		const CellCoord cell = it->second.cell;
		m_instances.erase(it);

		const auto cellIt = m_cells.find(cell);
		if (cellIt != m_cells.end())
		{
			cellIt->second.instanceIds.erase(uniqueId);
			m_dirtyCells.insert(cell);
		}

		return true;
	}

	bool InstancedFoliage::UpdateInstanceTransform(const uint64 uniqueId, const Vector3& position, const Quaternion& rotation, const Vector3& scale)
	{
		const auto it = m_instances.find(uniqueId);
		if (it == m_instances.end())
		{
			return false;
		}

		it->second.instance.position = position;
		it->second.instance.rotation = rotation;
		it->second.instance.scale = scale;

		const CellCoord oldCell = it->second.cell;
		const CellCoord newCell = ToCell(position);

		if (!(newCell == oldCell))
		{
			// The instance crossed a cell boundary - move it between cells.
			if (const auto oldIt = m_cells.find(oldCell); oldIt != m_cells.end())
			{
				oldIt->second.instanceIds.erase(uniqueId);
				m_dirtyCells.insert(oldCell);
			}

			it->second.cell = newCell;
			Cell& newCellData = GetOrCreateCell(newCell);
			newCellData.instanceIds.insert(uniqueId);
		}

		m_dirtyCells.insert(it->second.cell);
		return true;
	}

	bool InstancedFoliage::SetInstanceCollides(const uint64 uniqueId, const bool collides)
	{
		const auto it = m_instances.find(uniqueId);
		if (it == m_instances.end())
		{
			return false;
		}

		if (it->second.instance.collides == collides)
		{
			return true;
		}

		it->second.instance.collides = collides;
		m_dirtyCells.insert(it->second.cell);
		return true;
	}

	bool InstancedFoliage::TryGetInstance(const uint64 uniqueId, InstancedFoliageInstance& out) const
	{
		const auto it = m_instances.find(uniqueId);
		if (it == m_instances.end())
		{
			return false;
		}

		out = it->second.instance;
		return true;
	}

	void InstancedFoliage::UnloadPage(const uint16 pageIndex, const bool rebuild)
	{
		const auto it = m_pageInstances.find(pageIndex);
		if (it != m_pageInstances.end())
		{
			m_unloaded.reserve(m_unloaded.size() + it->second.size());
			for (const uint64 id : it->second)
			{
				m_unloaded.emplace_back(pageIndex, id);
			}
			m_pageInstances.erase(it);
			m_unloadingPages.insert(pageIndex);
		}

		if (rebuild)
		{
			RebuildDirtyCells();
		}
	}

	bool InstancedFoliage::RemoveUnloaded(const size_t maxCount)
	{
		for (size_t count = 0; count < maxCount && !m_unloaded.empty(); ++count)
		{
			const auto [pageIndex, id] = m_unloaded.back();
			m_unloaded.pop_back();

			const auto it = m_instances.find(id);
			if (it != m_instances.end() && it->second.instance.pageIndex == pageIndex)
			{
				RemoveInstance(id);
			}
		}

		if (m_unloaded.empty())
		{
			m_unloadingPages.clear();
		}

		return !m_unloaded.empty();
	}

	void InstancedFoliage::Clear()
	{
		for (auto& [coord, cell] : m_cells)
		{
			DestroyCellChunks(cell);
			if (cell.node)
			{
				m_scene.DestroySceneNode(*cell.node);
				cell.node = nullptr;
			}
		}

		m_cells.clear();
		m_instances.clear();
		m_pageInstances.clear();
		m_unloaded.clear();
		m_unloadingPages.clear();
		m_dirtyCells.clear();
		m_layers.clear();
		m_meshCache.clear();
		m_lodMeshes.clear();
	}

	InstancedFoliage::Cell& InstancedFoliage::GetOrCreateCell(const CellCoord& coord)
	{
		const auto it = m_cells.find(coord);
		if (it != m_cells.end())
		{
			return it->second;
		}

		Cell cell;
		cell.node = m_rootNode->CreateChildSceneNode();
		return m_cells.emplace(coord, std::move(cell)).first->second;
	}

	void InstancedFoliage::DestroyCellChunks(Cell& cell)
	{
		for (const PlantGroup& group : cell.groups)
		{
			for (const ChunkEntry& entry : group.chunks)
			{
				entry.chunk->DetachFromParent();
				m_scene.DestroySceneNode(*entry.node);
			}
		}
		cell.groups.clear();

		for (auto& entry : cell.collisions)
		{
			if (entry.collision)
			{
				entry.collision->DetachFromParent();
			}
			if (entry.node)
			{
				m_scene.DestroySceneNode(*entry.node);
			}
		}
		cell.collisions.clear();
	}

	bool InstancedFoliage::RebuildDirtyCells(const size_t maxCells)
	{
		if (m_dirtyCells.empty() && m_unloaded.empty())
		{
			return false;
		}

		PROFILE_SCOPE("InstancedFoliage::RebuildDirtyCells");

		constexpr size_t removalsPerStep = 512;
		if (RemoveUnloaded(maxCells == std::numeric_limits<size_t>::max() ? maxCells : removalsPerStep))
		{
			return true;
		}

		for (size_t count = 0; count < maxCells && !m_dirtyCells.empty(); ++count)
		{
			const CellCoord coord = *m_dirtyCells.begin();
			m_dirtyCells.erase(m_dirtyCells.begin());

			const auto it = m_cells.find(coord);
			if (it == m_cells.end())
			{
				continue;
			}

			Cell& cell = it->second;

			if (cell.instanceIds.empty())
			{
				// Cell no longer holds anything - tear it down completely.
				DestroyCellChunks(cell);
				if (cell.node)
				{
					m_scene.DestroySceneNode(*cell.node);
				}
				m_cells.erase(it);
				continue;
			}

			RebuildCell(coord, cell);
		}

		return !m_dirtyCells.empty();
	}

	void InstancedFoliage::RebuildCell(const CellCoord& coord, Cell& cell)
	{
		DestroyCellChunks(cell);

		if (!cell.node)
		{
			cell.node = m_rootNode->CreateChildSceneNode();
		}

		// Group this cell's instances by mesh so that each mesh can be batched on its own.
		struct Placement
		{
			FoliageInstanceData data;
			bool collides;
		};
		std::unordered_map<String, std::vector<Placement>> byMesh;
		for (const uint64 id : cell.instanceIds)
		{
			const auto recordIt = m_instances.find(id);
			if (recordIt == m_instances.end())
			{
				continue;
			}

			const InstancedFoliageInstance& instance = recordIt->second.instance;
			Placement& placement = byMesh[instance.meshName].emplace_back();
			placement.data.worldMatrix = BuildTransform(instance.position, instance.rotation, instance.scale);
			placement.collides = instance.collides;
		}

		for (const auto& [meshName, placements] : byMesh)
		{
			const MeshPtr mesh = GetMesh(meshName);
			if (!mesh || mesh->GetSubMeshCount() == 0)
			{
				continue;
			}

			// The same instances once per level of detail. Each frame the group decides which level draws
			// which of them.
			std::vector<std::pair<String, MeshPtr>> levels = GetLodMeshes(meshName);
			levels.emplace(levels.begin(), meshName, mesh);
			PlantGroup group;

			for (uint8 level = 0; level < levels.size(); ++level)
			{
				const auto& [levelMeshName, levelMesh] = levels[level];
				for (uint16 submeshIndex = 0; submeshIndex < levelMesh->GetSubMeshCount(); ++submeshIndex)
				{
					const FoliageLayerPtr layer = GetOrCreateLayer(levelMeshName, levelMesh, submeshIndex);

					auto chunk = std::make_shared<FoliageChunk>(layer, coord.x, coord.z, m_chunkSize);

					for (const Placement& placement : placements)
					{
						chunk->AddInstance(placement.data);
					}

					chunk->BuildBuffers(m_device);

					if (!group.lodGroup)
					{
						group.lodGroup = std::make_shared<FoliageLodGroup>(chunk->GetInstanceSpheres(), static_cast<uint8>(levels.size()));
						group.lodGroup->Update(m_lodViewpoints, m_lodDistanceScale, 0.0f);
					}
					chunk->SetLodGroup(group.lodGroup, level);

					SceneNode& chunkNode = m_scene.CreateSceneNode();
					chunkNode.AttachObject(*chunk);
					chunk->SetScene(&m_scene);

					// Render chunks carry no collision geometry of their own - collision is provided by a
					// dedicated InstancedMeshCollision proxy (built below). Exclude render chunks from
					// scene queries entirely so movement/camera queries don't waste time on them.
					chunk->SetQueryFlags(0);

					group.chunks.push_back(ChunkEntry{ chunk, &chunkNode, level });
				}
			}

			UpdateChunksInScene(cell, group);
			cell.groups.push_back(std::move(group));

			// Build a single collision proxy per mesh covering every collidable instance of that mesh.
			// One proxy per mesh (not per submesh) avoids reporting the same instance's collision once
			// per submesh, and only meshes that actually have a collision tree get one.
			if (!mesh->GetCollisionTree().IsEmpty())
			{
				auto collision = std::make_shared<InstancedMeshCollision>(
					"FoliageCollision_" + meshName + "_" + std::to_string(coord.x) + "_" + std::to_string(coord.z),
					mesh);

				for (const Placement& placement : placements)
				{
					if (placement.collides)
					{
						collision->AddInstance(placement.data.worldMatrix);
					}
				}

				if (collision->GetInstanceCount() > 0)
				{
					collision->Finalize();

					SceneNode* collisionNode = cell.node->CreateChildSceneNode();
					collisionNode->AttachObject(*collision);
					collision->SetScene(&m_scene);

					// Match the query flags used by terrain tiles and static mesh entities so that the
					// same movement/camera collision queries pick foliage up as solid world geometry.
					collision->SetQueryFlags(1 << 6);

					cell.collisions.push_back(CollisionEntry{ collision, collisionNode });
				}
			}
		}
	}

	void InstancedFoliage::UpdateChunksInScene(const Cell& cell, const PlantGroup& group) const
	{
		const bool cellVisible = m_visible && cell.visibleByDistance;
		for (const ChunkEntry& entry : group.chunks)
		{
			const bool isInScene = entry.node->GetParent() != nullptr;
			const bool drawsSomething = cellVisible && group.lodGroup->IsNeeded(entry.level);
			if (drawsSomething && !isInScene)
			{
				cell.node->AddChild(*entry.node);
			}
			else if (!drawsSomething && isInScene)
			{
				cell.node->RemoveChild(*entry.node);
			}
		}
	}

	FoliageLayerPtr InstancedFoliage::GetOrCreateLayer(const String& meshName, const MeshPtr& mesh, const uint16 submeshIndex)
	{
		const auto key = std::make_pair(meshName, submeshIndex);
		const auto it = m_layers.find(key);
		if (it != m_layers.end())
		{
			return it->second;
		}

		// One layer per (mesh, submesh). Material is left null so the chunk falls back to the
		// submesh's own material, which is what authored trees want (bark, canopy, etc.).
		auto layer = std::make_shared<FoliageLayer>(meshName + "#" + std::to_string(submeshIndex), mesh);
		layer->SetSubmeshIndex(submeshIndex);
		layer->GetSettings().castShadows = m_castShadows;

		m_layers.emplace(key, layer);
		return layer;
	}

	MeshPtr InstancedFoliage::GetMesh(const String& meshName)
	{
		const auto it = m_meshCache.find(meshName);
		if (it != m_meshCache.end())
		{
			return it->second;
		}

		MeshPtr mesh = MeshManager::Get().Load(meshName);
		if (!mesh)
		{
			WLOG("InstancedFoliage: failed to load mesh '" << meshName << "'");
		}

		m_meshCache.emplace(meshName, mesh);
		return mesh;
	}

	String InstancedFoliage::GetLodMeshName(const String& meshName, const uint8 level)
	{
		const size_t extension = meshName.rfind('.');
		String name = meshName;
		name.insert(extension == String::npos ? name.size() : extension, "_LOD" + std::to_string(level));
		return name;
	}

	const std::vector<std::pair<String, MeshPtr>>& InstancedFoliage::GetLodMeshes(const String& meshName)
	{
		const auto [it, isNew] = m_lodMeshes.try_emplace(meshName);
		if (isNew)
		{
			for (uint8 level = 1; level < FoliageLodGroup::MaxLevels; ++level)
			{
				const String lodName = GetLodMeshName(meshName, level);
				const MeshPtr lodMesh = AssetRegistry::HasFile(lodName) ? GetMesh(lodName) : nullptr;
				if (!lodMesh || lodMesh->GetSubMeshCount() == 0)
				{
					break;
				}
				it->second.emplace_back(lodName, lodMesh);
			}
		}
		return it->second;
	}

	Matrix4 InstancedFoliage::BuildTransform(const Vector3& position, const Quaternion& rotation, const Vector3& scale)
	{
		Matrix4 transform;
		transform.MakeTransform(position, scale, rotation);
		return transform;
	}

	uint64 InstancedFoliage::Raycast(const Ray& ray, float& outDistance) const
	{
		uint64 bestId = 0;
		float bestT = std::numeric_limits<float>::max();

		for (const auto& [id, record] : m_instances)
		{
			const auto meshIt = m_meshCache.find(record.instance.meshName);
			MeshPtr mesh = meshIt != m_meshCache.end() ? meshIt->second : nullptr;
			if (!mesh)
			{
				// Avoid mutating the cache from a const method - load without caching here.
				mesh = MeshManager::Get().Load(record.instance.meshName);
			}
			if (!mesh)
			{
				continue;
			}

			AABB worldBounds = mesh->GetBounds();
			worldBounds.Transform(BuildTransform(record.instance.position, record.instance.rotation, record.instance.scale));

			const auto [hit, t] = ray.IntersectsAABB(worldBounds);
			if (hit && t >= 0.0f && t < bestT)
			{
				bestT = t;
				bestId = id;
			}
		}

		if (bestId != 0)
		{
			outDistance = bestT;
		}
		return bestId;
	}

	void InstancedFoliage::QueryInstancesInRadius(const Vector3& center, const float radius, std::vector<uint64>& outIds) const
	{
		const float radiusSq = radius * radius;
		for (const auto& [id, record] : m_instances)
		{
			const float dx = record.instance.position.x - center.x;
			const float dz = record.instance.position.z - center.z;
			if (dx * dx + dz * dz <= radiusSq)
			{
				outIds.push_back(id);
			}
		}
	}

	void InstancedFoliage::GetInstancesForPage(const uint16 pageIndex, std::vector<InstancedFoliageInstance>& out) const
	{
		for (const auto& [id, record] : m_instances)
		{
			if (record.instance.pageIndex == pageIndex)
			{
				out.push_back(record.instance);
			}
		}
	}

	void InstancedFoliage::GetUsedPages(std::vector<uint16>& out) const
	{
		std::set<uint16> pages;
		for (const auto& [id, record] : m_instances)
		{
			pages.insert(record.instance.pageIndex);
		}
		out.assign(pages.begin(), pages.end());
	}

	void InstancedFoliage::SetVisible(const bool visible)
	{
		if (m_visible == visible)
		{
			return;
		}

		m_visible = visible;
		for (const auto& [coord, cell] : m_cells)
		{
			for (const PlantGroup& group : cell.groups)
			{
				UpdateChunksInScene(cell, group);
			}
		}
	}

	void InstancedFoliage::UpdateViewDistance(const Vector3& cameraPosition, const float deltaSeconds)
	{
		m_singleViewpoint.assign(1, cameraPosition);
		UpdateViewDistance(m_singleViewpoint, deltaSeconds);
	}

	void InstancedFoliage::UpdateViewDistance(const std::vector<Vector3>& viewpoints, const float deltaSeconds)
	{
		// While globally hidden no chunk is in the scene
		if (!m_visible)
		{
			return;
		}

		m_lodViewpoints = viewpoints;

		const bool unlimited = (m_viewDistance <= 0.0f);

		// Conservative cell radius (half-diagonal of a square cell) so a cell stays visible until it
		// is fully beyond the cull distance, avoiding pop-in at cell edges.
		const float cellRadius = m_chunkSize * 0.70710678f;
		const float cullDistance = m_viewDistance + cellRadius;
		const float maxDistSq = cullDistance * cullDistance;

		for (auto& [coord, cell] : m_cells)
		{
			bool visible = true;
			if (!unlimited)
			{
				const float centerX = (static_cast<float>(coord.x) + 0.5f) * m_chunkSize;
				const float centerZ = (static_cast<float>(coord.z) + 0.5f) * m_chunkSize;
				visible = std::any_of(viewpoints.begin(), viewpoints.end(), [&](const Vector3& viewpoint)
				{
					const float dx = centerX - viewpoint.x;
					const float dz = centerZ - viewpoint.z;
					return (dx * dx + dz * dz) <= maxDistSq;
				});
			}

			const bool visibilityChanged = cell.visibleByDistance != visible;
			cell.visibleByDistance = visible;
			if (!visible && !visibilityChanged)
			{
				continue;
			}

			for (const PlantGroup& group : cell.groups)
			{
				const bool levelsChanged = visible && group.lodGroup->Update(viewpoints, m_lodDistanceScale, deltaSeconds);
				if (visibilityChanged || levelsChanged)
				{
					UpdateChunksInScene(cell, group);
				}
			}
		}
	}
}

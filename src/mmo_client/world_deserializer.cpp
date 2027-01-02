
#include "world_deserializer.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "assets/asset_registry.h"
#include "base/chunk_writer.h"
#include "console/console_var.h"
#include "game_client/ambient_sound_emitters.h"
#include "game_common/world_entity_loader.h"
#include "game_common/world_foliage.h"
#include "game_states/login_state.h"
#include "graphics/graphics_device.h"
#include "log/default_log_levels.h"
#include "scene_graph/entity.h"
#include "scene_graph/instanced_foliage.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh.h"
#include "scene_graph/mesh_manager.h"
#include "scene_graph/prop_kit_manager.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/scene.h"
#include "math/placement_bounds.h"
#include "scene_graph/world_model_bounds.h"
#include "scene_graph/world_model.h"
#include "scene_graph/world_model_instance.h"
#include "scene_graph/world_model_manager.h"
#include "scene_graph/world_model_merge.h"
#include "base/profiler.h"

namespace mmo
{
	static const ChunkMagic VersionChunkMagic = MakeChunkMagic('MVER');
	static const ChunkMagic MeshNamesChunkMagic = MakeChunkMagic('MESH');
	static const ChunkMagic EntityChunkMagic = MakeChunkMagic('MENT');
	static const ChunkMagic TerrainChunkMagic = MakeChunkMagic('RRET');

	namespace
	{
		ConsoleVar* GetWorldModelMergingVar()
		{
			return ConsoleVarMgr::RegisterConsoleVar("gxWorldModelMerging",
				"Whether each world model group's static geometry is merged into one mesh per material (a few draw calls per group). Takes effect for world models loaded afterwards.", "1");
		}

		std::vector<AmbientSoundSource> ToAmbientSources(const std::vector<PlacedSoundEmitter>& emitters)
		{
			std::vector<AmbientSoundSource> sources;
			sources.reserve(emitters.size());
			for (const PlacedSoundEmitter& emitter : emitters)
			{
				sources.push_back(AmbientSoundSource{ emitter.soundEntryId, emitter.position, emitter.volume, emitter.maxDistance });
			}
			return sources;
		}
	}

	struct ClientWorldInstance::WorldModelPreparation
	{
		uint16 pageIndex = 0;
		WorldEntityLoader::MapEntity entity;
		bool merging = true;

		/// World models still to load: the placed one, then its children, depth first.
		std::vector<String> pendingModels;
		std::set<String> knownModels;

		/// Loaded world models, in load order, waiting for their merged geometry.
		std::vector<WorldModelPtr> models;
		size_t nextMerge = 0;

		/// The loaded world models by path, to find child models for the bounds.
		std::map<String, WorldModelPtr> modelsByPath;

		/// Kept by GetWorldBounds.
		std::optional<AABB> worldBounds;

		/// The placement's world-space bounds including every child model, null if the placed model is missing.
		/// Meant for when all models are loaded.
		const AABB& GetWorldBounds()
		{
			if (!worldBounds)
			{
				const AABB localBounds = GetWorldModelBounds(entity.meshName, [this](const String& path) -> const WorldModel*
					{
						const auto it = modelsByPath.find(path);
						return it != modelsByPath.end() ? it->second.get() : nullptr;
					});
				worldBounds = TransformPlacementBounds(localBounds, entity.position, entity.rotation, entity.scale);
			}
			return *worldBounds;
		}

		/// Keeps the merged geometry alive until the instance holds it itself.
		std::vector<std::shared_ptr<const void>> mergedGeometry;

		/// Whether the outdoor clusters of the placement are built (after every model's own merge).
		bool clustersMerged = false;

		std::vector<String> pendingKits;

		std::vector<String> pendingMeshes;
		std::set<String> knownMeshes;

		void QueueMeshes(const std::vector<String>& meshPaths)
		{
			for (const String& path : meshPaths)
			{
				if (knownMeshes.insert(path).second)
				{
					pendingMeshes.push_back(path);
				}
			}
		}
	};

	ClientWorldInstanceDeserializer::ClientWorldInstanceDeserializer(ClientWorldInstance& world)
		: ChunkReader()
		, m_world(world)
	{
		m_ignoreUnhandledChunks = true;

		AddChunkHandler(*VersionChunkMagic, true, *this, &ClientWorldInstanceDeserializer::ReadVersionChunk);
	}

	ClientWorldInstance::~ClientWorldInstance()
	{
		m_mergeWork.reset();
		m_mergeQueue.stop();
		m_mergeThread.join();
		WorldModelInstance::SetMergeExecutor(nullptr);

		// Ensure all entities are unloaded properly
		for (auto it = m_entities.begin(); it != m_entities.end(); ++it)
		{
			Entity* entity = it->second.entity;
			SceneNode* node = it->second.node;
			entity->DetachFromParent();
			m_scene.DestroyEntity(*entity);
			m_scene.DestroySceneNode(*node);
		}
		m_entities.clear();

		// Ensure all world models are unloaded properly
		for (auto it = m_worldModels.begin(); it != m_worldModels.end(); ++it)
		{
			if (it->second.instance)
			{
				it->second.instance->Destroy(m_scene);
				it->second.instance->DetachFromParent();
			}
			if (it->second.node)
			{
				m_scene.DestroySceneNode(*it->second.node);
			}
		}
		m_worldModels.clear();
	}

	ClientWorldInstance::ClientWorldInstance(Scene& scene, SceneNode& rootNode, const String& name, asio::io_service& workQueue, asio::io_service& dispatcher)
		: m_workQueue(workQueue)
		, m_dispatcher(dispatcher)
		, m_name(name)
		, m_scene(scene)
		, m_rootNode(rootNode)
	{
		// Authored foliage (trees) is rendered through hardware-instanced cells that are a few
		// terrain tiles wide so that each cell batches enough instances to be worth instancing.
		m_foliage = std::make_unique<InstancedFoliage>(scene, GraphicsDevice::Get(), static_cast<float>(terrain::constants::PageSize) / 4.0f);

		// Keep the merged geometry of world models that streamed out, so walking back into a town does
		// not merge it again (GPU readbacks of every mesh included). The source meshes stay cached anyway.
		WorldModelInstance::SetMergedGeometryRetention(256 * 1024 * 1024);

		m_mergeWork = std::make_unique<asio::io_service::work>(m_mergeQueue);
		m_mergeThread = std::thread([this]() { m_mergeQueue.run(); });
		WorldModelInstance::SetMergeExecutor([this](std::function<void()> job) { m_mergeQueue.post(std::move(job)); });

		LoadPlacementReach();
	}

	void ClientWorldInstance::LoadPlacementReach()
	{
		// A world without such placements has no index
		const String fileName = PlacementReachIndex::GetFileName(GetWorldDirectory());
		if (!AssetRegistry::HasFile(fileName))
		{
			return;
		}

		const std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(fileName);
		if (!file)
		{
			ELOG("Failed to open file " << fileName << "!");
			return;
		}

		io::StreamSource source{ *file };
		io::Reader reader{ source };
		PlacementReachIndex index;
		if (!index.Read(reader))
		{
			ELOG("Failed to read file " << fileName << "!");
			return;
		}
		m_reachingPlacements.SetIndex(std::move(index));
	}

	String ClientWorldInstance::GetWorldDirectory() const
	{
		String directory = m_name;
		std::replace(directory.begin(), directory.end(), '\\', '/');
		return directory;
	}

	void ClientWorldInstance::LoadPageEntities(uint8 x, uint8 y)
	{
		const uint16 pageIndex = BuildPageIndex(x, y);

		String baseFileName = (std::filesystem::path(m_name) / "Entities" / std::to_string(pageIndex)).string();
		std::transform(baseFileName.begin(), baseFileName.end(), baseFileName.begin(), [](char c) { return c == '\\' ? '/' : c; });

		PROFILE_SCOPE("Stream: LoadPageEntities");

		// The placements of this page may still be waiting for their removal, and would be taken for the new ones
		RemovePlacements(std::numeric_limits<size_t>::max());

		// With the slash, since the directory of page 1024 also starts the name of the one of page 10240
		auto files = AssetRegistry::ListFiles(baseFileName + "/", ".wobj");

		for (const auto& file : files)
		{
			// A building that stands on other pages too comes with the first of them, see below
			if (!m_reachingPlacements.IsReaching(GetPlacementIdFromFile(file), pageIndex))
			{
				PostEntityFile(pageIndex, file);
			}
		}

		m_loadedPages.insert(pageIndex);

		for (const ReachingPlacement& placement : m_reachingPlacements.OnPageLoaded(x, y))
		{
			PostEntityFile(placement.originPage, GetWorldDirectory() + "/Entities/" + std::to_string(placement.originPage) + "/" + std::to_string(placement.uniqueId) + ".wobj");
		}

		LoadPageFoliage(x, y);
	}

	void ClientWorldInstance::PostEntityFile(const uint16 pageIndex, const String& file)
	{
		std::weak_ptr weak = weak_from_this();
		++m_pendingEntityFiles;
		m_workQueue.post([weak, pageIndex, file]()
			{
				const auto strong = weak.lock();
				if (!strong)
				{
					return;
				}

				strong->InternalLoadPageEntity(pageIndex, file);
			});
	}

	bool ClientWorldInstance::IsPlacementWanted(const uint16 pageIndex, const uint64 uniqueId) const
	{
		return m_reachingPlacements.IsReaching(uniqueId, pageIndex) ? m_reachingPlacements.IsWanted(uniqueId) : m_loadedPages.contains(pageIndex);
	}

	void ClientWorldInstance::UnloadPageEntities(uint8 x, uint8 y)
	{
		PROFILE_SCOPE("Stream: UnloadPageEntities");
		const uint16 pageIndex = BuildPageIndex(x, y);
		m_loadedPages.erase(pageIndex);
		const std::vector<uint64> outOfReach = m_reachingPlacements.OnPageUnloaded(x, y);

		for (const auto& [uniqueId, placement] : m_entities)
		{
			if (placement.pageIndex == pageIndex)
			{
				m_entityRemovals.push_back(uniqueId);
			}
		}

		for (const auto& [uniqueId, placement] : m_worldModels)
		{
			// A building that stands on other pages too stays as long as one of them is loaded
			const bool unload = m_reachingPlacements.IsReaching(uniqueId, placement.pageIndex) ?
				std::find(outOfReach.begin(), outOfReach.end(), uniqueId) != outOfReach.end() :
				placement.pageIndex == pageIndex;
			if (unload)
			{
				m_worldModelRemovals.push_back(uniqueId);
			}
		}
		PostRemovalStep();

		if (m_foliage)
		{
			m_foliage->UnloadPage(pageIndex, false);
			PostTreeCellStep();
		}
	}

	void ClientWorldInstance::PostRemovalStep()
	{
		if (m_removalStepPosted || (m_entityRemovals.empty() && m_worldModelRemovals.empty()))
		{
			return;
		}

		m_removalStepPosted = true;
		m_dispatcher.post([weak = weak_from_this()]()
			{
				const auto strong = weak.lock();
				if (!strong)
				{
					return;
				}

				PROFILE_SCOPE("Stream: RemovePlacements");
				constexpr size_t placementsPerStep = 4;
				strong->m_removalStepPosted = false;
				strong->RemovePlacements(placementsPerStep);
				strong->PostRemovalStep();
			});
	}

	bool ClientWorldInstance::RemovePlacements(const size_t maxCount)
	{
		for (size_t count = 0; count < maxCount; ++count)
		{
			if (!m_entityRemovals.empty())
			{
				const auto it = m_entities.find(m_entityRemovals.back());
				m_entityRemovals.pop_back();
				if (it == m_entities.end())
				{
					continue;
				}

				RemoveAmbientSounds(ambient_sound_owner::MapEntity, it->first);

				Entity* entity = it->second.entity;
				SceneNode* node = it->second.node;
				entity->DetachFromParent();
				m_scene.DestroyEntity(*entity);
				m_scene.DestroySceneNode(*node);
				m_entities.erase(it);
			}
			else if (!m_worldModelRemovals.empty())
			{
				const auto it = m_worldModels.find(m_worldModelRemovals.back());
				m_worldModelRemovals.pop_back();
				if (it == m_worldModels.end())
				{
					continue;
				}

				if (m_reachingPlacements.IsReaching(it->first, it->second.pageIndex))
				{
					DLOG("Removed far-reaching world model " << it->first);
				}

				RemoveAmbientSounds(ambient_sound_owner::WorldModel, it->first);

				if (it->second.instance)
				{
					it->second.instance->Destroy(m_scene);
					it->second.instance->DetachFromParent();
				}
				if (it->second.node)
				{
					m_scene.DestroySceneNode(*it->second.node);
				}
				m_worldModels.erase(it);

				// A world model can have hundreds of parts, so it has a step of its own
				count += 3;
			}
			else
			{
				break;
			}
		}

		return !m_entityRemovals.empty() || !m_worldModelRemovals.empty();
	}

	void ClientWorldInstance::PostTreeCellStep()
	{
		if (m_treeCellStepPosted)
		{
			return;
		}

		m_treeCellStepPosted = true;
		m_dispatcher.post([weak = weak_from_this()]()
			{
				const auto strong = weak.lock();
				if (!strong)
				{
					return;
				}

				strong->m_treeCellStepPosted = false;
				if (strong->m_foliage && strong->m_foliage->RebuildDirtyCells(1))
				{
					strong->PostTreeCellStep();
					return;
				}

				// Only now a page counts as loaded: the loading screen waits for its trees
				strong->m_pendingFoliageFiles -= strong->m_foliageFilesInCells;
				strong->m_foliageFilesInCells = 0;
			});
	}

	void ClientWorldInstance::UnloadAllEntities()
	{
		m_entityRemovals.clear();
		m_worldModelRemovals.clear();

		// Unload regular entities
		for (auto it = m_entities.begin(); it != m_entities.end();)
		{
			RemoveAmbientSounds(ambient_sound_owner::MapEntity, it->first);

			Entity* entity = it->second.entity;
			SceneNode* node = it->second.node;
			entity->DetachFromParent();
			m_scene.DestroyEntity(*entity);
			m_scene.DestroySceneNode(*node);
			it = m_entities.erase(it);
		}

		// Unload world models
		for (auto it = m_worldModels.begin(); it != m_worldModels.end();)
		{
			RemoveAmbientSounds(ambient_sound_owner::WorldModel, it->first);

			if (it->second.instance)
			{
				it->second.instance->Destroy(m_scene);
				it->second.instance->DetachFromParent();
			}
			if (it->second.node)
			{
				m_scene.DestroySceneNode(*it->second.node);
			}
			it = m_worldModels.erase(it);
		}

		if (m_foliage)
		{
			m_foliage->Clear();
		}

		m_loadedPages.clear();
		m_reachingPlacements.Clear();
	}

	void ClientWorldInstance::RemoveAmbientSounds(const uint8 ownerKind, const uint64 uniqueId) const
	{
		if (m_ambientSounds)
		{
			m_ambientSounds->Remove(static_cast<ambient_sound_owner::Type>(ownerKind), uniqueId);
		}
	}

	Entity* ClientWorldInstance::CreateMapEntity(const String& meshName, const Vector3& position, const Quaternion& orientation, const Vector3& scale, uint64 uniqueId)
	{
		PROFILE_SCOPE("Stream: CreateMapEntity");
		const String entityName = "Entity_" + std::to_string(uniqueId);
		if (m_scene.HasEntity(entityName))
		{
			return m_scene.GetEntity(entityName);
		}

		// Create scene node
		SceneNode* node = m_rootNode.CreateChildSceneNode();
		node->SetPosition(position);
		node->SetOrientation(orientation);
		node->SetScale(scale);

		// Create entity
		Entity* entity = m_scene.CreateEntity(entityName, meshName);
		node->AttachObject(*entity);
		entity->SetQueryFlags(1 | (1 << 6));

		// Small props disappear earlier than large ones, at about the same size on screen
		constexpr float MaxEntityViewDistance = 256.0f;
		const float maxScale = std::max({ std::abs(scale.x), std::abs(scale.y), std::abs(scale.z) });
		const float radius = entity->GetMesh() ? entity->GetMesh()->GetBoundRadius() * maxScale : MaxEntityViewDistance;
		entity->SetRenderingDistance(std::min(GetPropViewDistance(radius), MaxEntityViewDistance));

		const PagePosition page = GetPagePosition(position);
		m_entities.emplace(uniqueId, EntityPlacement{ .pageIndex= BuildPageIndex(page.x(), page.y()), .entity= entity, .node= node });

		if (m_ambientSounds && entity->GetMesh() && !entity->GetMesh()->GetSoundEmitters().empty())
		{
			std::vector<PlacedSoundEmitter> emitters;
			AppendPlacedSoundEmitters(*entity->GetMesh(), position, orientation, scale, emitters);
			m_ambientSounds->Add(ambient_sound_owner::MapEntity, uniqueId, ToAmbientSources(emitters));
		}

		return entity;
	}

	WorldModelInstance* ClientWorldInstance::CreateWorldModelEntity(const String& assetName, const Vector3& position, const Quaternion& orientation, const Vector3& scale, uint64 uniqueId, const std::vector<String>& kitPaths, const uint32 zoneId)
	{
		PROFILE_SCOPE("Stream: CreateWorldModelEntity");
		// Check if already exists
		auto it = m_worldModels.find(uniqueId);
		if (it != m_worldModels.end())
		{
			return it->second.instance.get();
		}

		const String instanceName = "WorldModel_" + std::to_string(uniqueId);

		// Load the world model
		WorldModelPtr worldModel = WorldModelManager::Get().Load(assetName);
		if (!worldModel)
		{
			ELOG("Failed to load world model: " << assetName);
			return nullptr;
		}

		// Create the world model instance
		auto worldModelInstance = std::make_unique<WorldModelInstance>(instanceName, worldModel);
		worldModelInstance->SetQueryFlags(1 | (1 << 6));
		worldModelInstance->SetPlacementZone(zoneId);

		// Hardware-instanced world model geometry (draw-call batching). Client-only: both editors
		// keep the per-entity path, because the world editor picks world models by hitting a child
		// entity and its transform gizmo needs those entities to exist.
		//
		// Must be set before the node attach below - geometry is created on first attach.
		if (const ConsoleVar* batchVar = ConsoleVarMgr::RegisterConsoleVar("gxWorldModelBatching",
			"Whether world model geometry is rendered with hardware instancing instead of one draw call per mesh reference. Takes effect for world models loaded afterwards.", "1"))
		{
			worldModelInstance->SetBatchingEnabled(batchVar->GetBoolValue());
		}

		// Static geometry merging: each group's meshes baked into one mesh per material. Takes
		// precedence over batching where both are on.
		if (const ConsoleVar* mergeVar = GetWorldModelMergingVar())
		{
			worldModelInstance->SetMergingEnabled(mergeVar->GetBoolValue());
		}

		// Prop kits are loaded here, on the main thread (this runs from the dispatcher-posted
		// lambda), because resource managers must not be touched from the loader thread. They must
		// be set before the node attach below - kit content is built with the geometry on first attach.
		if (!kitPaths.empty())
		{
			std::vector<PropKitPtr> kits;
			kits.reserve(kitPaths.size());
			for (const String& kitPath : kitPaths)
			{
				PropKitPtr kit = PropKitManager::Get().Load(kitPath);
				if (!kit)
				{
					WLOG("Placement " << uniqueId << ": prop kit " << kitPath << " failed to load");
					continue;
				}
				kits.push_back(std::move(kit));
			}
			worldModelInstance->SetPropKits(std::move(kits));
		}

		// Create scene node
		SceneNode* node = m_rootNode.CreateChildSceneNode();
		node->SetPosition(position);
		node->SetOrientation(orientation);
		node->SetScale(scale);
		node->AttachObject(*worldModelInstance);

		// The placement transform comes from the node, so this has to follow the attach above
		if (m_ambientSounds)
		{
			std::vector<PlacedSoundEmitter> emitters;
			worldModelInstance->CollectSoundEmitters(emitters);
			if (!emitters.empty())
			{
				m_ambientSounds->Add(ambient_sound_owner::WorldModel, uniqueId, ToAmbientSources(emitters));
			}
		}

		// Get the raw pointer before moving ownership
		WorldModelInstance* rawInstance = worldModelInstance.get();

		const PagePosition page = GetPagePosition(position);
		m_worldModels.emplace(uniqueId, WorldModelPlacement{
			.pageIndex = BuildPageIndex(page.x(), page.y()),
			.instance = std::move(worldModelInstance),
			.node = node
		});

		if (m_reachingPlacements.IsReaching(uniqueId, BuildPageIndex(page.x(), page.y())))
		{
			DLOG("Placed far-reaching world model " << uniqueId);
		}

		return rawInstance;
	}

	uint32 ClientWorldInstance::GetWorldModelZone(const Vector3& point) const
	{
		WorldModelZoneHit hit;
		for (const auto& [uniqueId, placement] : m_worldModels)
		{
			placement.instance->FindZone(point, hit);
		}

		return hit.zoneId;
	}

	void ClientWorldInstance::InternalLoadPageEntity(uint16 pageIndex, const String& filename)
	{
		std::unique_ptr<std::istream> filePtr = AssetRegistry::OpenFile(filename);
		if (!filePtr)
		{
			ELOG("Failed to open file " << filename << "!");
			--m_pendingEntityFiles;
			return;
		}

		io::StreamSource source{ *filePtr };
		io::Reader reader{ source };
		WorldEntityLoader loader;
		if (!loader.Read(reader))
		{
			ELOG("Failed to read file " << filename << "!");
			--m_pendingEntityFiles;
			return;
		}

		// Read the entity's meshes, world model, materials and textures here, so the main thread does not
		// pay the disk latency of each first open inside its frame when it creates the entity.
		AssetRegistry::PrefetchReferences(filename);

		const auto& entity = loader.GetEntity();

		std::weak_ptr weak = weak_from_this();
		m_dispatcher.post([weak, pageIndex, entity]()
			{
				auto strong = weak.lock();
				if (!strong)
				{
					return;
				}

				--strong->m_pendingEntityFiles;

				if (!strong->IsPlacementWanted(pageIndex, entity.uniqueId))
				{
					return;
				}

				// Handle different entity types
				if (entity.entityType == WorldEntityType::WorldModel)
				{
					// Loads its resources over several steps before the instance is created
					strong->BeginWorldModelEntity(pageIndex, entity);
				}
				else
				{
					// Create regular mesh entity
					Entity* object = strong->CreateMapEntity(
						entity.meshName,
						entity.position,
						entity.rotation,
						entity.scale,
						entity.uniqueId
					);

					if (object)
					{
						// Apply material overrides
						for (const auto& materialOverride : entity.materialOverrides)
						{
							if (materialOverride.materialIndex >= object->GetNumSubEntities())
							{
								WLOG("Entity has material override for material index greater than entity material count! Skipping material override");
								continue;
							}

							object->GetSubEntity(materialOverride.materialIndex)->SetMaterial(MaterialManager::Get().Load(materialOverride.materialName));
						}
					}
				}
			});
	}

	void ClientWorldInstance::BeginWorldModelEntity(const uint16 pageIndex, const WorldEntityLoader::MapEntity& entity)
	{
		if (m_worldModels.contains(entity.uniqueId))
		{
			return;
		}

		// Its pages went and came back while it was still being prepared: that preparation goes on
		for (const auto& [key, weak] : m_preparations)
		{
			if (const auto pending = weak.lock(); pending && pending->entity.uniqueId == entity.uniqueId)
			{
				return;
			}
		}

		auto preparation = std::make_shared<WorldModelPreparation>();
		preparation->pageIndex = pageIndex;
		preparation->entity = entity;
		preparation->pendingModels.push_back(entity.meshName);
		preparation->knownModels.insert(entity.meshName);
		preparation->pendingKits = entity.kitPaths;
		if (const ConsoleVar* mergeVar = GetWorldModelMergingVar())
		{
			preparation->merging = mergeVar->GetBoolValue();
		}

		// Released by ContinueWorldModelEntity once the instance exists or the preparation is dropped
		++m_pendingWorldModels;
		m_preparations.emplace(preparation.get(), preparation);
		ContinueWorldModelEntity(preparation);
	}

	void ClientWorldInstance::PostPreparationStep(const std::shared_ptr<WorldModelPreparation>& preparation)
	{
		std::weak_ptr weak = weak_from_this();
		m_dispatcher.post([weak, preparation]()
			{
				if (const auto strong = weak.lock())
				{
					strong->ContinueWorldModelEntity(preparation);
				}
			});
	}

	void ClientWorldInstance::PostPreparationStepAfterMerge(const std::shared_ptr<WorldModelPreparation>& preparation)
	{
		// The merge thread works in order, so this runs right after the merge. The preparation moves along: it must not
		// end on that thread.
		m_mergeQueue.post([weak = weak_from_this(), &dispatcher = m_dispatcher, preparation]() mutable
			{
				dispatcher.post([weak = std::move(weak), preparation = std::move(preparation)]()
					{
						if (const auto strong = weak.lock())
						{
							strong->ContinueWorldModelEntity(preparation);
						}
					});
			});
	}

	void ClientWorldInstance::ContinueWorldModelEntity(const std::shared_ptr<WorldModelPreparation>& preparation)
	{
		PROFILE_SCOPE("Stream: WorldModel step");

		// The page streamed out again before the placement was ready: whatever was loaded stays cached
		if (!IsPlacementWanted(preparation->pageIndex, preparation->entity.uniqueId))
		{
			--m_pendingWorldModels;
			m_preparations.erase(preparation.get());
			return;
		}

		WorldModelPreparation& prep = *preparation;
		if (!prep.pendingModels.empty())
		{
			const String path = std::move(prep.pendingModels.back());
			prep.pendingModels.pop_back();

			// A missing child is reported by WorldModelManager and skipped by the instance as well
			if (WorldModelPtr model = WorldModelManager::Get().Load(path))
			{
				std::vector<String> meshPaths;
				WorldModelInstance::CollectMeshDependencies(*model, meshPaths);
				prep.QueueMeshes(meshPaths);

				for (const WorldModelChildRef& childRef : model->GetChildRefs())
				{
					if (childRef.visible && !childRef.wmoPath.empty() && prep.knownModels.insert(childRef.wmoPath).second)
					{
						prep.pendingModels.push_back(childRef.wmoPath);
					}
				}

				prep.modelsByPath[path] = model;
				prep.models.push_back(std::move(model));
			}
		}
		else if (!prep.pendingKits.empty())
		{
			const String path = std::move(prep.pendingKits.back());
			prep.pendingKits.pop_back();

			if (const PropKitPtr kit = PropKitManager::Get().Load(path))
			{
				std::vector<String> meshPaths;
				for (const WorldModelMeshRef& prop : kit->props)
				{
					if (prop.visible && !prop.meshPath.empty())
					{
						meshPaths.push_back(prop.meshPath);
					}
				}
				prep.QueueMeshes(meshPaths);
			}
		}
		else if (!prep.pendingMeshes.empty())
		{
			// Meshes already in the cache cost nothing, so a step continues until one actually loads
			while (!prep.pendingMeshes.empty())
			{
				const String path = std::move(prep.pendingMeshes.back());
				prep.pendingMeshes.pop_back();

				const bool cached = MeshManager::Get().Find(path) != nullptr;
				MeshManager::Get().Load(path);
				if (!cached)
				{
					break;
				}
			}
		}
		else if (prep.merging && prep.nextMerge < prep.models.size())
		{
			// A group per step: a town shell alone merges for ~100 ms
			if (auto merged = WorldModelInstance::PrewarmMergedGeometry(prep.models[prep.nextMerge], 1))
			{
				prep.mergedGeometry.push_back(std::move(merged));
				++prep.nextMerge;
			}
		}
		else if (prep.merging && !prep.clustersMerged)
		{
			// The outdoor clusters of the whole placement (it and its children), a group per step as well
			const auto rootIt = prep.modelsByPath.find(prep.entity.meshName);
			if (rootIt == prep.modelsByPath.end() || !rootIt->second)
			{
				prep.clustersMerged = true;
			}
			else
			{
				bool isWaiting = false;
				if (auto clusters = WorldModelInstance::PrewarmClusterGeometry(rootIt->second, 1, &isWaiting))
				{
					prep.mergedGeometry.push_back(std::move(clusters));
					prep.clustersMerged = true;
				}
				else if (isWaiting)
				{
					PostPreparationStepAfterMerge(preparation);
					return;
				}
			}
		}
		else
		{
			if (!m_reachingPlacements.GetIndex().Covers(prep.entity.uniqueId, prep.entity.position, prep.GetWorldBounds()))
			{
				WLOG("World model " << prep.entity.meshName << " (" << prep.entity.uniqueId << ") reaches over more pages than " << PlacementReachIndex::GetFileName(GetWorldDirectory())
					<< " says, so it can vanish close to the player. Run mmo_edit --bake-placement-reach for this world.");
			}

			// Everything is cached now, so this only creates the instances and their entities
			CreateWorldModelEntity(prep.entity.meshName, prep.entity.position, prep.entity.rotation, prep.entity.scale, prep.entity.uniqueId, prep.entity.kitPaths, prep.entity.zoneId);
			--m_pendingWorldModels;
			m_preparations.erase(preparation.get());
			return;
		}

		PostPreparationStep(preparation);
	}

	bool ClientWorldInstance::HasPendingWorldModels(const std::function<bool(const AABB&)>& isRelevant) const
	{
		if (m_pendingEntityFiles.load() > 0 || m_pendingFoliageFiles.load() > 0)
		{
			return true;
		}

		for (const auto& [key, weak] : m_preparations)
		{
			const std::shared_ptr<WorldModelPreparation> preparation = weak.lock();
			if (!preparation)
			{
				continue;
			}

			// Until the placed model and all of its child models are loaded, where the placement
			// shows is not known: it counts (child models can stand anywhere around the root).
			if (preparation->models.empty() || !preparation->pendingModels.empty())
			{
				return true;
			}

			const AABB& worldBounds = preparation->GetWorldBounds();
			if (worldBounds.IsNull() || isRelevant(worldBounds))
			{
				return true;
			}
		}

		return false;
	}

	void ClientWorldInstance::LoadPageFoliage(const uint8 x, const uint8 y)
	{
		const uint16 pageIndex = BuildPageIndex(x, y);

		String fileName = (std::filesystem::path(m_name) / "Foliage" / (std::to_string(pageIndex) + ".hfol")).string();
		std::transform(fileName.begin(), fileName.end(), fileName.begin(), [](char c) { return c == '\\' ? '/' : c; });

		std::weak_ptr weak = weak_from_this();
		++m_pendingFoliageFiles;
		m_workQueue.post([weak, pageIndex, fileName]()
			{
				const auto strong = weak.lock();
				if (!strong)
				{
					return;
				}

				strong->InternalLoadPageFoliage(pageIndex, fileName);
			});
	}

	void ClientWorldInstance::InternalLoadPageFoliage(const uint16 pageIndex, const String& filename)
	{
		// A page without authored foliage simply has no file - that is not an error.
		std::unique_ptr<std::istream> filePtr = AssetRegistry::OpenFile(filename);
		if (!filePtr)
		{
			--m_pendingFoliageFiles;
			return;
		}

		io::StreamSource source{ *filePtr };
		io::Reader reader{ source };
		WorldFoliageLoader loader;
		if (!loader.Read(reader))
		{
			ELOG("Failed to read foliage file " << filename << "!");
			--m_pendingFoliageFiles;
			return;
		}

		// The tree meshes, their materials and textures, read ahead of the main thread's cell rebuild.
		AssetRegistry::PrefetchReferences(filename);

		PostPageTreesStep(pageIndex, std::make_shared<const std::vector<FoliageInstance>>(loader.TakeInstances()), 0);
	}

	void ClientWorldInstance::PostPageTreesStep(const uint16 pageIndex, const std::shared_ptr<const std::vector<FoliageInstance>>& trees, const size_t first)
	{
		std::weak_ptr weak = weak_from_this();
		m_dispatcher.post([weak, pageIndex, trees, first]()
			{
				const auto strong = weak.lock();
				if (!strong)
				{
					return;
				}

				if (!strong->m_foliage || !strong->m_loadedPages.contains(pageIndex))
				{
					--strong->m_pendingFoliageFiles;
					return;
				}

				PROFILE_SCOPE("Stream: PageTrees");

				constexpr size_t treesPerStep = 256;
				const size_t end = std::min(first + treesPerStep, trees->size());
				for (size_t i = first; i < end; ++i)
				{
					const FoliageInstance& source = (*trees)[i];
					InstancedFoliageInstance instance;
					instance.uniqueId = source.uniqueId;
					instance.meshName = source.meshName;
					instance.position = source.position;
					instance.rotation = source.rotation;
					instance.scale = source.scale;
					instance.pageIndex = pageIndex;
					instance.collides = source.collides;
					strong->m_foliage->AddInstance(instance);
				}

				if (end < trees->size())
				{
					strong->PostPageTreesStep(pageIndex, trees, end);
					return;
				}

				// The GPU buffers of the cells touched by this page are built on the main thread, a cell per step.
				++strong->m_foliageFilesInCells;
				strong->PostTreeCellStep();
			});
	}

	bool ClientWorldInstanceDeserializer::ReadVersionChunk(io::Reader& reader, const uint32 chunkHeader, const uint32 chunkSize)
	{
		ASSERT(chunkHeader == *VersionChunkMagic);

		// Read version
		m_version = 0;
		reader >> io::read<uint32>(m_version);

		// Check if version is supported
		if (m_version >= world_version::Version_0_0_0_1)
		{
			AddChunkHandler(*MeshNamesChunkMagic, false, *this, &ClientWorldInstanceDeserializer::ReadMeshNamesChunk);
			AddChunkHandler(*TerrainChunkMagic, false, *this, &ClientWorldInstanceDeserializer::ReadTerrainChunk);
			return true;
		}

		ELOG("Unsupported world version: " << m_version);
		return false;
	}

	bool ClientWorldInstanceDeserializer::ReadMeshNamesChunk(io::Reader& reader, const uint32 chunkHeader, const uint32 chunkSize)
	{
		ASSERT(chunkHeader == *MeshNamesChunkMagic);

		RemoveChunkHandler(*MeshNamesChunkMagic);

		if (m_version == world_version::Version_0_0_0_1)
		{
			AddChunkHandler(*EntityChunkMagic, false, *this, &ClientWorldInstanceDeserializer::ReadEntityChunk);
		}
		else if (m_version == world_version::Version_0_0_0_2)
		{
			AddChunkHandler(*EntityChunkMagic, false, *this, &ClientWorldInstanceDeserializer::ReadEntityChunkV2);
		}

		if (!m_meshNames.empty())
		{
			ELOG("Duplicate mesh names chunk detected!");
			return false;
		}

		const size_t contentStart = reader.getSource()->position();
		while (reader.getSource()->position() - contentStart < chunkSize)
		{
			String meshName;
			if (!(reader >> io::read_string(meshName)))
			{
				ELOG("Failed to read world file: Unexpected end of file");
				return false;
			}

			m_meshNames.emplace_back(std::move(meshName));
		}

		return reader;
	}

	bool ClientWorldInstanceDeserializer::ReadEntityChunk(io::Reader& reader, const uint32 chunkHeader, const uint32 chunkSize)
	{
		ASSERT(chunkHeader == *EntityChunkMagic);

		if (m_meshNames.empty())
		{
			ELOG("No mesh names known, can't read entity chunks before mesh chunk!");
			return false;
		}

		if (chunkSize != sizeof(MapEntityChunkContent))
		{
			ELOG("Entity chunk has incorrect chunk size, found " << log_hex_digit(chunkSize) << " bytes, expected " << log_hex_digit(sizeof(MapEntityChunkContent)) << " bytes");
			return false;
		}

		MapEntityChunkContent content;
		reader.readPOD(content);
		if (!reader)
		{
			ELOG("Failed to read map entity chunk content, unexpected end of file!");
			return false;
		}

		if (content.meshNameIndex >= m_meshNames.size())
		{
			ELOG("Map entity chunk references unknown mesh names!");
			return false;
		}

		m_world.CreateMapEntity(m_meshNames[content.meshNameIndex], content.position, content.rotation, content.scale, content.uniqueId);
		return reader;
	}

	bool ClientWorldInstanceDeserializer::ReadEntityChunkV2(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		ASSERT(chunkHeader == *EntityChunkMagic);

		if (m_meshNames.empty())
		{
			ELOG("No mesh names known, can't read entity chunks before mesh chunk!");
			return false;
		}

		uint32 uniqueId;
		uint32 meshNameIndex;
		Vector3 position;
		Quaternion rotation;
		Vector3 scale;
		if (!(reader 
			>> io::read<uint32>(uniqueId) 
			>> io::read<uint32>(meshNameIndex) 
			>> io::read<float>(position.x)
			>> io::read<float>(position.y)
			>> io::read<float>(position.z)
			>> io::read<float>(rotation.w)
			>> io::read<float>(rotation.x)
			>> io::read<float>(rotation.y)
			>> io::read<float>(rotation.z)
			>> io::read<float>(scale.x)
			>> io::read<float>(scale.y)
			>> io::read<float>(scale.z)
			))
		{
			ELOG("Failed to read map entity chunk content, unexpected end of file!");
			return false;
		}

		ASSERT(position.IsValid());
		ASSERT(!rotation.IsNaN());
		ASSERT(scale.IsValid());

		if (meshNameIndex >= m_meshNames.size())
		{
			ELOG("Map entity chunk references unknown mesh names!");
			return false;
		}

		struct MaterialOverride
		{
			uint8 materialIndex;
			String materialName;
		};

		std::vector<MaterialOverride> materialOverrides;

		uint8 numMaterialOverrides;
		if (!(reader >> io::read<uint8>(numMaterialOverrides)))
		{
			ELOG("Failed to read material override count for map entity chunk, unexpected end of file!");
			return false;
		}

		materialOverrides.resize(numMaterialOverrides);
		for (uint8 i = 0; i < numMaterialOverrides; ++i)
		{
			if (!(reader >> io::read<uint8>(materialOverrides[i].materialIndex) >> io::read_container<uint16>(materialOverrides[i].materialName)))
			{
				ELOG("Failed to read material override for map entity chunk, unexpected end of file!");
				return false;
			}
		}

		if (Entity* entity = m_world.CreateMapEntity(m_meshNames[meshNameIndex], position, rotation, scale, uniqueId))
		{
			// Apply material overrides
			for (const auto& materialOverride : materialOverrides)
			{
				if (materialOverride.materialIndex >= entity->GetNumSubEntities())
				{
					WLOG("Entity has material override for material index greater than entity material count! Skipping material override");
					continue;
				}

				entity->GetSubEntity(materialOverride.materialIndex)->SetMaterial(MaterialManager::Get().Load(materialOverride.materialName));
			}
		}

		return reader;
	}

	bool ClientWorldInstanceDeserializer::ReadTerrainChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize)
	{
		ASSERT(chunkHeader == *TerrainChunkMagic);

		uint8 hasTerrain;
		if (!(reader >> io::read<uint8>(hasTerrain)))
		{
			ELOG("Failed to read terrain chunk: Unexpected end of file");
			return false;
		}

		if (hasTerrain)
		{
			// Ensure terrain is created
			m_world.m_terrain = std::make_unique<terrain::Terrain>(m_world.m_scene, nullptr, 64, 64);
			m_world.m_terrain->SetBaseFileName(m_world.m_name + "/Terrain");
			m_world.m_terrain->SetTileSceneQueryFlags(1 << 6);

			// Merged quarter-page terrain rendering (draw-call batching). Client-only: the world
			// editor keeps the per-tile path so terrain editing works unchanged.
			if (const ConsoleVar* batchVar = ConsoleVarMgr::RegisterConsoleVar("gxTerrainBatching", "Whether terrain is rendered in merged quarter-page batches instead of one draw call per tile. Takes effect when terrain pages (re)load.", "1"))
			{
				m_world.m_terrain->SetBatchRenderingEnabled(batchVar->GetBoolValue());
			}
		}

		// Read terrain default material
		String defaultMaterialName;
		if (!(reader >> io::read_container<uint16>(defaultMaterialName)))
		{
			ELOG("Failed to read terrain default material name: Unexpected end of file");
			return false;
		}

		if (hasTerrain)
		{
			m_world.GetTerrain()->SetDefaultMaterial(MaterialManager::Get().Load(defaultMaterialName));
		}

		// Optional trailing sea level (worlds saved before it existed have their sea at 0).
		const size_t readSoFar = sizeof(uint8) + sizeof(uint16) + defaultMaterialName.size();
		if (chunkSize >= readSoFar + sizeof(float))
		{
			float seaLevel = terrain::constants::DefaultSeaLevel;
			if (!(reader >> io::read<float>(seaLevel)))
			{
				ELOG("Failed to read terrain sea level: Unexpected end of file");
				return false;
			}

			if (hasTerrain)
			{
				m_world.GetTerrain()->SetSeaLevel(seaLevel);
			}
		}

		return reader;
	}
}

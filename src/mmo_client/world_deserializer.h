#pragma once

#include "base/chunk_reader.h"
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <asio/io_service.hpp>

#include "base/id_generator.h"
#include "math/aabb.h"
#include "math/quaternion.h"
#include "math/vector3.h"
#include "paging/page.h"
#include "terrain/terrain.h"
#include "game_client/world_streaming_utils.h"
#include "game_common/placement_reach.h"
#include "game_common/world_entity_loader.h"

namespace mmo
{
	class Entity;
	class SceneNode;
	class Scene;
	class WorldModelInstance;
	class InstancedFoliage;
	class AmbientSoundEmitters;
	struct FoliageInstance;

	namespace world_version
	{
		enum Type
		{
			Latest = -1,

			Version_0_0_0_1 = 0x0001,

			Version_0_0_0_2 = 0x0002,

			Version_0_0_0_3 = 0x0003,
		};
	}

	typedef world_version::Type WorldVersion;

	class ClientWorldInstance : public std::enable_shared_from_this<ClientWorldInstance>
	{
	public:
		friend class ClientWorldInstanceDeserializer;

	public:
		explicit ClientWorldInstance(Scene& scene, SceneNode& rootNode, const String& name, asio::io_service& workQueue, asio::io_service& dispatcher);
		~ClientWorldInstance();

		bool HasTerrain() const { return m_terrain != nullptr; }

		terrain::Terrain* GetTerrain() const { return m_terrain.get(); }

		/// @brief Gets the hardware-instanced foliage (trees) renderer, or nullptr if not loaded.
		InstancedFoliage* GetInstancedFoliage() const { return m_foliage.get(); }

		void LoadPageEntities(uint8 x, uint8 y);

		void UnloadPageEntities(uint8 x, uint8 y);

		void UnloadAllEntities();

		/// @brief Whether page entity or foliage files are still being read, or world models still
		///        being prepared.
		/// @details World models are created over several dispatcher steps, so a caller that must see
		///          the finished world (the loading screen) keeps pumping the work queue and dispatcher
		///          until this returns false. Foliage files count too, so the loading screen also
		///          waits for a page's trees.
		bool HasPendingEntityLoads() const { return m_pendingEntityFiles.load() > 0 || m_pendingFoliageFiles.load() > 0 || m_pendingWorldModels > 0; }

		/// @brief Number of entity and foliage files in flight plus world model preparations still
		///        pending. Zero exactly when HasPendingEntityLoads() is false; used for progress display.
		size_t GetPendingEntityLoadCount() const { return static_cast<size_t>(m_pendingEntityFiles.load()) + static_cast<size_t>(m_pendingFoliageFiles.load()) + static_cast<size_t>(m_pendingWorldModels); }

		/// @brief Whether content that may pass a bounds test is still on its way: an entity or
		///        foliage file not handled yet (where its content lands is not known), or a world
		///        model placement still being prepared whose bounds (child world models included)
		///        pass the test. A placement whose model or child models are not all loaded yet
		///        always counts.
		/// @param isRelevant Tests a placement's world-space bounds, e.g. against a camera frustum.
		bool HasPendingWorldModels(const std::function<bool(const AABB&)>& isRelevant) const;

		/// @brief Sets where placements register the looping sounds of their meshes, or null for none.
		/// @details Placements created from then on register; unloading a placement removes its
		///          sounds again. The instance never touches the target from its destructor, so the
		///          owner clears it when it drops the world.
		void SetAmbientSounds(AmbientSoundEmitters* ambientSounds) { m_ambientSounds = ambientSounds; }

	protected:
		Entity* CreateMapEntity(const String& meshName, const Vector3& position, const Quaternion& orientation, const Vector3& scale, uint64 uniqueId);

		WorldModelInstance* CreateWorldModelEntity(const String& assetName, const Vector3& position, const Quaternion& orientation, const Vector3& scale, uint64 uniqueId, const std::vector<String>& kitPaths, uint32 zoneId);

	public:
		/// @brief Gets the zone the areas of the loaded world models define at a point, e.g. of an inn.
		/// @param point The point in world space.
		/// @return The zone, or 0 if no area covers the point and the zone of the terrain counts.
		[[nodiscard]] uint32 GetWorldModelZone(const Vector3& point) const;

	protected:

		/// @brief Removes the mesh sounds a placement registered, if any.
		void RemoveAmbientSounds(uint8 ownerKind, uint64 uniqueId) const;

		static uint16 BuildPageIndex(uint8 x, const uint8 y)
		{
			return (x << 8) | y;
		}

		static PagePosition GetPagePosition(const Vector3& pos)
		{
			return PagePosition(static_cast<uint32>(GetTerrainPageIndex(pos.x)), static_cast<uint32>(GetTerrainPageIndex(pos.z)));
		}

		/// @brief Reads the world's index of placements that stand on more than their own page, if it has one.
		void LoadPlacementReach();

		/// @brief Gets the directory of the world's pages with forward slashes.
		[[nodiscard]] String GetWorldDirectory() const;

		/// @brief Queues an entity file to be read on the background thread.
		void PostEntityFile(uint16 pageIndex, const String& file);

		/// @brief Whether a placement still has to be there: its page is loaded, or any page it stands on for those in the index.
		[[nodiscard]] bool IsPlacementWanted(uint16 pageIndex, uint64 uniqueId) const;

		void InternalLoadPageEntity(uint16 pageIndex, const String& filename);

		/// @brief A streamed world model placement whose resources are loaded one step at a time.
		struct WorldModelPreparation;

		/// @brief Starts preparing a streamed world model placement. Main thread only.
		/// @details Instantiating a world model the first time loads its file, every child world model,
		///          prop kit, mesh, material and texture, and merges its geometry - hundreds of
		///          milliseconds for a town. Each of those becomes its own dispatcher step instead, so the
		///          streaming budget spreads them over frames; the final step only creates the instance.
		void BeginWorldModelEntity(uint16 pageIndex, const WorldEntityLoader::MapEntity& entity);

		/// @brief Runs one step of a preparation and queues the next one, or creates the instance.
		void ContinueWorldModelEntity(const std::shared_ptr<WorldModelPreparation>& preparation);

		void PostPreparationStep(const std::shared_ptr<WorldModelPreparation>& preparation);

		/// @brief Queues the next step of a preparation for when the merge thread is done with what it has now.
		void PostPreparationStepAfterMerge(const std::shared_ptr<WorldModelPreparation>& preparation);

		/// @brief Loads the instanced foliage (.hfol) file for the given page, if present.
		void LoadPageFoliage(uint8 x, uint8 y);

		/// @brief Reads a page foliage file on the background thread and queues instance creation.
		void InternalLoadPageFoliage(uint16 pageIndex, const String& filename);

		/// @brief Queues adding the trees of a page, some per dispatcher step.
		/// @param first The first tree to add.
		void PostPageTreesStep(uint16 pageIndex, const std::shared_ptr<const std::vector<FoliageInstance>>& trees, size_t first);

		/// @brief Queues the rebuild of the changed tree cells, one dispatcher step per cell.
		void PostTreeCellStep();

		/// @brief Queues the removal of the placements in m_removals, one dispatcher step for a few of them.
		void PostRemovalStep();

		/// @brief Removes placements that are waiting for it.
		/// @param maxCount The most placements to remove.
		/// @return True if there are some left.
		bool RemovePlacements(size_t maxCount);

	private:
		asio::io_service& m_workQueue;
		asio::io_service& m_dispatcher;

		/// @brief Merges the geometry of world models (WorldModelInstance::SetMergeExecutor) on a thread of its own, so that
		///        the files of the pages and figures ahead do not wait for a town to be merged.
		asio::io_service m_mergeQueue;
		std::unique_ptr<asio::io_service::work> m_mergeWork;
		std::thread m_mergeThread;

		String m_name;
		Scene& m_scene;
		SceneNode& m_rootNode;
		IdGenerator<uint64> m_entityIdGenerator{ 1 };
		std::unique_ptr<terrain::Terrain> m_terrain;

		struct EntityPlacement
		{
			uint16 pageIndex;
			Entity* entity;
			SceneNode* node;
		};

		struct WorldModelPlacement
		{
			uint16 pageIndex;
			std::unique_ptr<WorldModelInstance> instance;
			SceneNode* node;
		};

		std::map<uint64, EntityPlacement> m_entities;
		std::map<uint64, WorldModelPlacement> m_worldModels;

		std::set<uint16> m_loadedPages;

		/// @brief Loads and unloads the placements that stand on more than their own page, e.g. the town of Haven.
		ReachingPlacementStreaming m_reachingPlacements;

		/// @brief Entity files posted to the work queue whose result has not been handled on the main thread yet.
		std::atomic<uint32> m_pendingEntityFiles{ 0 };

		/// @brief Foliage files posted to the work queue whose result has not been handled on the main thread yet.
		std::atomic<uint32> m_pendingFoliageFiles{ 0 };

		/// @brief Foliage files still counted in m_pendingFoliageFiles whose trees wait for their cells to be rebuilt.
		uint32 m_foliageFilesInCells = 0;

		/// @brief Whether a step that rebuilds tree cells is queued.
		bool m_treeCellStepPosted = false;

		/// @brief Entities and world models of unloaded pages that still have to be removed. Removing all of a page
		///        takes longer than a frame.
		std::vector<uint64> m_entityRemovals;
		std::vector<uint64> m_worldModelRemovals;

		/// @brief Whether a step that removes placements is queued.
		bool m_removalStepPosted = false;

		/// @brief World model preparations that have neither created their instance nor been dropped yet.
		uint32 m_pendingWorldModels = 0;

		/// @brief The preparations counted by m_pendingWorldModels, for HasPendingWorldModels.
		std::map<const WorldModelPreparation*, std::weak_ptr<WorldModelPreparation>> m_preparations;

		/// @brief Hardware-instanced renderer for authored foliage (trees) loaded per page.
		std::unique_ptr<InstancedFoliage> m_foliage;

		/// @brief Receives the mesh sounds of streamed placements. Not owned; may be null.
		AmbientSoundEmitters* m_ambientSounds = nullptr;
	};

	/// @brief Supports deserializing a world from a file.
	class ClientWorldInstanceDeserializer final : public ChunkReader
	{
	public:
		explicit ClientWorldInstanceDeserializer(ClientWorldInstance& world);
		~ClientWorldInstanceDeserializer() override = default;

	protected:
		bool ReadVersionChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		bool ReadMeshNamesChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		bool ReadEntityChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		bool ReadEntityChunkV2(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

		bool ReadTerrainChunk(io::Reader& reader, uint32 chunkHeader, uint32 chunkSize);

	private:

		struct MapEntityChunkContent
		{
			uint64 uniqueId;
			uint32 meshNameIndex;
			Vector3 position;
			Quaternion rotation;
			Vector3 scale;
		};

		uint32 m_version;
		ClientWorldInstance& m_world;
		std::vector<String> m_meshNames;
	};
}

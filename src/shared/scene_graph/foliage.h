// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "foliage_layer.h"
#include "foliage_chunk.h"
#include "base/typedefs.h"
#include "math/aabb.h"
#include "math/vector3.h"
#include "math/vector4.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <vector>

namespace mmo
{
	class Scene;
	class SceneNode;
	class Camera;
	class GraphicsDevice;

	class MaterialInterface;

	/// @brief Result of sampling the terrain at a candidate foliage position.
	struct FoliagePlacementSample
	{
		/// @brief True if the position is valid for placement (on terrain, not a hole, etc.).
		bool valid = false;

		/// @brief Terrain height at the position.
		float height = 0.0f;

		/// @brief Terrain surface normal at the position.
		Vector3 normal = Vector3::UnitY;

		/// @brief The terrain tile's assigned material at the position (the painted .hmat or .hmi,
		///        not the per-tile wrapper). May be null. Used to gate foliage per material/instance.
		const MaterialInterface* baseMaterial = nullptr;

		/// @brief Coverage of each of the four terrain layers at the position (0-1).
		float coverage[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

		/// @brief Painted terrain vertex colour at the position (RGBA, 0-1). Becomes the instance
		///        tint, so a ground-matched foliage material can shade itself like the ground.
		Vector4 color { 1.0f, 1.0f, 1.0f, 1.0f };
	};

	/// @brief Callback function type for sampling terrain data at a position.
	/// @param x World X coordinate.
	/// @param z World Z coordinate.
	/// @param outSample Output sample populated with height, normal, material and coverage.
	/// @return True if a valid sample was produced, false otherwise.
	using TerrainSampleCallback = std::function<bool(float x, float z, FoliagePlacementSample& outSample)>;

	/// @brief Settings for the foliage system.
	struct FoliageSettings
	{
		/// @brief Size of each foliage chunk in world units.
		float chunkSize = 32.0f;

		/// @brief Maximum distance at which foliage is visible.
		float maxViewDistance = 150.0f;

		/// @brief Number of chunks to keep loaded around the camera.
		int32 loadRadius = 5;

		/// @brief Whether to enable frustum culling for chunks.
		bool frustumCulling = true;

		/// @brief Whether to enable distance-based LOD.
		bool enableLOD = true;

		/// @brief Global density multiplier (0.0 to 1.0).
		float globalDensityMultiplier = 1.0f;

		/// @brief Milliseconds per Update spent creating and regenerating chunks, nearest to the camera first,
		///        and unloading distant ones. At least one chunk of each kind is handled per Update; those
		///        waiting for a rebuild keep their old instances. 0 handles every pending chunk at once.
		float rebuildBudgetMs = 2.0f;
	};

	/// @brief Key for identifying a chunk by its coordinates.
	struct ChunkKey
	{
		int32 x;
		int32 z;

		bool operator<(const ChunkKey& other) const
		{
			if (x != other.x)
			{
				return x < other.x;
			}
			return z < other.z;
		}

		bool operator==(const ChunkKey& other) const
		{
			return x == other.x && z == other.z;
		}
	};

	/// @brief Main foliage system class that manages foliage layers and rendering.
	/// @details The Foliage class provides efficient grass and vegetation rendering
	///          using GPU instancing. It divides the world into chunks and generates
	///          foliage instances based on layer settings and terrain data.
	class Foliage final
	{
	public:
		/// @brief Creates a new foliage system.
		/// @param scene The scene to add foliage to.
		/// @param device The graphics device for creating GPU resources.
		explicit Foliage(Scene& scene, GraphicsDevice& device);

		~Foliage();

	public:
		/// @brief Gets the current foliage settings.
		[[nodiscard]] const FoliageSettings& GetSettings() const
		{
			return m_settings;
		}

		/// @brief Sets the foliage settings.
		/// @param settings The new settings to apply.
		void SetSettings(const FoliageSettings& settings);

		/// @brief Sets the terrain sample callback used for foliage placement.
		/// @param callback Function to query terrain height, normal, material and coverage.
		void SetTerrainSampleCallback(TerrainSampleCallback callback);

		/// @brief Adds a new foliage layer. The chunks of the existing layers are kept.
		/// @param layer The layer to add.
		void AddLayer(const FoliageLayerPtr& layer);

		/// @brief Removes a foliage layer by name.
		/// @param name The name of the layer to remove.
		/// @return True if the layer was found and removed.
		bool RemoveLayer(const String& name);

		/// @brief Gets a foliage layer by name.
		/// @param name The name of the layer to find.
		/// @return The layer, or nullptr if not found.
		[[nodiscard]] FoliageLayerPtr GetLayer(const String& name) const;

		/// @brief Gets all foliage layers.
		[[nodiscard]] const std::vector<FoliageLayerPtr>& GetLayers() const
		{
			return m_layers;
		}

		/// @brief Clears all layers and chunks.
		void Clear();

		/// @brief Updates the foliage system based on camera position.
		/// @param camera The current camera for visibility calculations.
		void Update(Camera& camera);

		/// @brief Rebuilds all foliage chunks.
		/// @details Call this after modifying layer settings.
		void RebuildAll();

		/// @brief Forces the next Update() to re-evaluate which chunks are active.
		/// @details Use after adding or removing layers while the camera is stationary so that
		///          new layers get chunks created (and removed ones cleaned up) immediately.
		void InvalidateActiveChunks();

		/// @brief Rebuilds foliage in a specific world region, for example when its terrain has been loaded.
		/// @details The chunks keep their old instances until it is their turn, so nothing vanishes meanwhile.
		/// @param region The AABB region to rebuild.
		void RebuildRegion(const AABB& region);

		/// @brief Gets the total number of active chunks.
		[[nodiscard]] size_t GetActiveChunkCount() const
		{
			return m_activeChunks.size();
		}

		/// @brief Gets the total number of foliage instances across all chunks.
		[[nodiscard]] size_t GetTotalInstanceCount() const;

		/// @brief Sets whether the foliage system is visible.
		/// @param visible True to show foliage, false to hide.
		void SetVisible(bool visible);

		/// @brief Gets whether the foliage system is visible.
		[[nodiscard]] bool IsVisible() const
		{
			return m_visible;
		}

		/// @brief Gets the scene this foliage system belongs to.
		[[nodiscard]] Scene& GetScene() const
		{
			return m_scene;
		}

		/// @brief Gets the graphics device used by this foliage system.
		[[nodiscard]] GraphicsDevice& GetGraphicsDevice() const
		{
			return m_device;
		}

		/// @brief Gets the root scene node for foliage.
		[[nodiscard]] SceneNode* GetRootNode() const
		{
			return m_rootNode;
		}

		/// @brief Sets the bounds within which foliage can be generated.
		/// @param bounds The world-space bounds.
		void SetBounds(const AABB& bounds);

		/// @brief Gets the current foliage bounds.
		[[nodiscard]] const AABB& GetBounds() const
		{
			return m_bounds;
		}

	private:
		/// @brief Generates foliage instances for a chunk.
		/// @param chunk The chunk to populate.
		/// @param layer The layer to generate instances for.
		void GenerateChunkInstances(FoliageChunk& chunk, const FoliageLayer& layer);

		/// @brief Creates the chunk of a layer at the given coordinates.
		/// @param chunkX Chunk X coordinate.
		/// @param chunkZ Chunk Z coordinate.
		/// @param layer The layer this chunk belongs to.
		/// @return The new chunk.
		FoliageChunkPtr CreateChunk(int32 chunkX, int32 chunkZ, const FoliageLayerPtr& layer);

		/// @brief Puts a chunk that has just been built into the scene if something grows on it, or takes it out.
		/// @details Every layer has a chunk everywhere in reach, and most of them are empty. Around a town that were 7000
		///          objects to look at in every pass.
		void UpdateChunkInScene(FoliageChunk& chunk);

		/// @brief Converts world position to chunk coordinates.
		/// @param worldPos World position.
		/// @param chunkX Output chunk X coordinate.
		/// @param chunkZ Output chunk Z coordinate.
		void WorldToChunk(const Vector3& worldPos, int32& chunkX, int32& chunkZ) const;

		/// @brief Updates which chunks should be active based on camera position. Those which do not exist
		///        yet are only noted in m_missingChunks.
		/// @param camera The current camera.
		void UpdateActiveChunks(Camera& camera);

		/// @brief Notes the chunks that are too far from the camera in m_distantChunks.
		/// @param cameraChunkX Camera's chunk X coordinate.
		/// @param cameraChunkZ Camera's chunk Z coordinate.
		void FindDistantChunks(int32 cameraChunkX, int32 cameraChunkZ);

		/// @brief Removes a chunk and its node from the scene.
		void DetachChunk(FoliageChunk& chunk);

	private:
		using LayerChunkKey = std::pair<const FoliageLayer*, ChunkKey>;

		/// @brief A chunk within reach of the camera that has not been created yet.
		struct MissingChunk
		{
			FoliageLayerPtr layer;
			ChunkKey key;
			int32 distanceSq;
		};

	private:
		Scene& m_scene;
		GraphicsDevice& m_device;
		SceneNode* m_rootNode = nullptr;

		FoliageSettings m_settings;
		TerrainSampleCallback m_terrainSample;

		std::vector<FoliageLayerPtr> m_layers;

		/// @brief Map from layer + chunk key to chunk. A chunk keeps its layer alive.
		std::map<LayerChunkKey, FoliageChunkPtr> m_chunks;

		/// @brief Currently active (visible) chunks.
		std::vector<FoliageChunkPtr> m_activeChunks;

		/// @brief Chunks within reach that wait for being created, the nearest one last.
		std::vector<MissingChunk> m_missingChunks;

		/// @brief Chunks out of reach that wait for being unloaded.
		std::vector<LayerChunkKey> m_distantChunks;

		/// @brief Chunks of removed layers that still have to leave the scene.
		std::vector<FoliageChunkPtr> m_retiredChunks;

		/// @brief Makes the names of the chunks' nodes unique: a layer can come back before its old chunks are gone.
		uint64 m_createdNodes = 0;

		/// @brief Whether an active chunk may need a rebuild. There are thousands of them to look at otherwise.
		bool m_hasPendingRebuilds = true;

		/// @brief Scratch list of active chunks waiting for a rebuild, kept to reuse its storage.
		std::vector<FoliageChunk*> m_pendingRebuilds;

		/// @brief World bounds for foliage generation.
		AABB m_bounds;

		/// @brief Whether the foliage system is visible.
		bool m_visible = true;

		/// @brief Camera position and chunk the active chunks were gathered for. The chunk is empty when they
		///        have to be gathered again.
		Vector3 m_lastCameraPosition;
		std::optional<ChunkKey> m_activeCenter;

		/// @brief Whether a full rebuild is needed.
		bool m_needsRebuild = false;
	};
}

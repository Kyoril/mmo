#pragma once

#include "base/typedefs.h"

#include "base/grid.h"
#include "graphics/material.h"
#include "math/aabb.h"
#include "math/vector4.h"
#include "terrain.h"

#include <unordered_map>
#include <array>
#include <atomic>

#include "base/chunk_reader.h"
#include "base/chunk_writer.h"
#include "scene_graph/mesh.h"
#include "terrain/water_lookup.h"
#include "terrain/water_mesh_build.h"
#include "terrain_io/page_lod.h"

#include <functional>

namespace mmo
{
	class SceneNode;
	class ManualRenderObject;
}

namespace mmo
{
	namespace terrain
	{
		class Terrain;
		class Tile;
		class TerrainBatch;

		class CoverageMap;

		typedef uint32 TextureId;
		typedef uint32 LayerId;
		typedef std::unordered_map<TextureId, LayerId> TextureLayerMap;
		typedef std::unordered_map<LayerId, TextureId> LayerTextureMap;

		class Page final : public ChunkReader
		{
		public:
			explicit Page(Terrain &terrain, int32 x, int32 z);
			~Page();

		public:
			/// @brief Synchronously prepares the page (parse + finalize). Equivalent to
			///        BeginPrepare() + PrepareParse() + FinalizePrepare() and kept for callers that
			///        do not stream (editor, tools).
			bool Prepare();

			/// @brief Starts a preparation cycle (main thread). Clears a pending unload cancellation
			///        and claims the preparing state.
			/// @return true if preparation was started by this call — the caller must then run
			///         PrepareParse() (any thread) followed by FinalizePrepare() (main thread).
			///         false if the page is already prepared or a preparation is in flight.
			bool BeginPrepare();

			/// @brief Reads and parses the page file. Thread-safe part of preparation: no scene,
			///        material or GPU objects are touched (material references are collected by name
			///        and resolved in FinalizePrepare). May run on a background thread.
			bool PrepareParse();

			/// @brief Completes preparation on the main thread: resolves the parsed material names
			///        through the MaterialManager and marks the page as prepared.
			bool FinalizePrepare();

			/// @brief Aborts an in-flight preparation after PrepareParse() failed.
			void AbortPrepare();

			bool Load();

			/// @brief Takes the page out of the scene and frees everything Load() built.
			void Unload();

			/// @brief Takes the page out of the scene, but only puts aside what Load() built, since freeing hundreds of
			///        tiles takes longer than a frame. Call ContinueUnload() until it is done.
			void BeginUnload();

			/// @brief Frees a part of what BeginUnload() put aside.
			/// @return True once nothing is left. The page can be loaded again at any time.
			bool ContinueUnload();

			void Destroy();

			Tile *GetTile(uint32 x, uint32 y);

			Tile *GetTileAt(float x, float z);

			Terrain &GetTerrain();

			uint32 GetX() const;

			uint32 GetY() const;

			uint32 GetID() const;

			float GetHeightAt(size_t x, size_t y) const;

			uint32 GetColorAt(size_t x, size_t y) const;

			uint32 GetLayersAt(size_t x, size_t y) const;

			/// @brief The material a tile is drawn with: its own, or the terrain's default material when it has none.
			/// @param x Tile X index within the page (0..15).
			/// @param y Tile Y index within the page (0..15).
			/// @remark Works on a prepared page; the tiles themselves do not need to exist.
			[[nodiscard]] MaterialPtr GetTileMaterial(uint32 x, uint32 y) const;

			float GetSmoothHeightAt(float x, float y) const;

			/// @brief Gets the height of the surface as it is drawn at a page-local position, including the inner vertices,
			///        which GetSmoothHeightAt leaves out.
			float GetSurfaceHeightAt(float x, float y) const;

			Vector3 GetSmoothNormalAt(float x, float y) const;

			/** rief Get the vertex colour at a page-local position, interpolated across the
			 *         cell's triangle fan exactly as the renderer does (RGBA, 0..1 each).
			 *
			 * Includes the cell's inner vertex, which is painted independently of its corners.
			 */
			Vector4 GetSmoothColorAt(float x, float y) const;

			void UpdateTiles(int fromX, int fromZ, int toX, int toZ, bool normalsOnly = false);

			void UpdateTileCoverage(int fromX, int fromZ, int toX, int toZ);

			Vector3 GetNormalAt(uint32 x, uint32 z) const;
			/** \brief Get inner-vertex height at page-local inner grid coordinates.
			 *
			 * Inner grid is sized constants::InnerVerticesPerPageSide per side.
			 */
			float GetInnerHeightAt(size_t x, size_t y) const;

			/** \brief Set inner-vertex height at page-local inner grid coordinates. */
			void SetInnerHeightAt(size_t x, size_t y, float value);

			/** \brief Get inner-vertex vertex color (ARGB) at page-local inner grid coordinates. */
			uint32 GetInnerColorAt(size_t x, size_t y) const;

			/** \brief Set inner-vertex vertex color (ARGB) at page-local inner grid coordinates. */
			void SetInnerColorAt(size_t x, size_t y, uint32 color);

			/** \brief Get inner-vertex normal (decoded) at page-local inner grid coordinates. */
			Vector3 GetInnerNormalAt(size_t x, size_t y) const;

			/** \brief Set inner-vertex normal (encoded) at page-local inner grid coordinates. */
			void SetInnerNormalAt(size_t x, size_t y, const Vector3 &normal);

			Vector3 CalculateNormalAt(uint32 x, uint32 z);

			Vector3 GetTangentAt(uint32 x, uint32 z);

			Vector3 CalculateTangentAt(uint32 x, uint32 z);

			bool IsPrepared() const;

			bool IsPreparing() const;

			bool IsLoaded() const;

			bool IsLoadable() const;

			/// @brief Whether this page is a prepared ocean placeholder: its page file does not exist,
			///        so it holds no terrain at all and is open ocean at the terrain's sea level.
			/// @remark A placeholder allocates no terrain arrays, creates no tiles and no water render
			///         object, is never marked changed and is never saved. It reports prepared and,
			///         once Load() ran, loaded, so streaming treats it like any other page. Returns
			///         false while the page is not prepared, which is how "no file" stays
			///         distinguishable from "not streamed in yet".
			[[nodiscard]] bool IsOceanPlaceholder() const;

			/// @brief Turns a prepared ocean placeholder into a real, editable page: flat terrain at
			///        seabedHeight, every water quad of every tile filled with ocean at seaLevel.
			/// @details Marks the page changed so the editor saves it. If the placeholder was loaded,
			///          its tiles and water render object are built right away. Main thread only.
			/// @param seabedHeight Terrain height of the new page.
			/// @param seaLevel Water surface height of the new page.
			/// @return True if the page was a placeholder and has been materialised.
			bool MaterializeOceanPlaceholder(float seabedHeight, float seaLevel);

			/// @brief Gets the outer terrain heights (OuterVerticesPerPageSide² floats, page-local).
			/// @return The heights, or null while the page holds no terrain (not prepared, or an ocean
			///         placeholder).
			[[nodiscard]] const float* GetOuterHeights() const { return m_heightmap.empty() ? nullptr : m_heightmap.data(); }

			const AABB &GetBoundingBox() const;

			void UpdateTileSelectionQuery();

			bool IsChanged() const { return m_changed; }

			bool Save();

			String GetPageFilename() const;

			/// @brief Gets the texture manager name of a render batch quadrant's coverage texture.
			String GetBatchCoverageTextureName(uint32 quadX, uint32 quadY) const;

			/// @brief Derives this page's distant-terrain LOD from its current (possibly unsaved) data.
			/// @remark The page must be prepared.
			void BuildLod(terrain_io::PageLodData &out) const;

			void NotifyTileMaterialChanged(uint32 x, uint32 y);

			void SetHeightAt(unsigned int x, unsigned int z, float value);

			void SetColorAt(size_t x, size_t y, uint32 color);

			void SetLayerAt(unsigned int x, unsigned int z, uint8 layer, float value);

			/// @brief Sets the packed layer weights of a page-local splat pixel as they are (one byte
			///        per layer, layer 0 in the low byte) and marks the page changed.
			/// @param x Page-local pixel X (0..PixelsPerPage-1).
			/// @param z Page-local pixel Z (0..PixelsPerPage-1).
			/// @param packed The packed weights.
			void SetLayersAt(unsigned int x, unsigned int z, uint32 packed);

			uint32 GetArea(uint32 localTileX, uint32 localTileY) const;

			void SetArea(uint32 localTileX, uint32 localTileY, uint32 area);

			SceneNode *GetSceneNode() const { return m_pageNode; }

			/// @brief Gets a non-owning view of this page's water arrays for the pure lookup helpers.
			/// @return The view. Its pointers are null while the page is unloaded, which the helpers
			///			treat as "no water" rather than crashing.
			[[nodiscard]] water_lookup::PageWaterView GetWaterView() const
			{
				if (m_waterQuadMasks.empty() || m_waterTypes.empty() || m_waterVertexHeights.empty())
				{
					return water_lookup::PageWaterView{};
				}

				return water_lookup::PageWaterView{ m_waterQuadMasks.data(), m_waterTypes.data(), m_waterVertexHeights.data() };
			}

			/// @brief Sets the callback resolving a liquid type to its surface material asset name.
			/// @param resolver The callback. Pass an empty function to fall back to the page's own
			///			water material name for every type.
			/// @remark Installed once by the client or the editor from the water profile table. The
			///			terrain library deliberately does not depend on client_data, so the mapping is
			///			injected rather than looked up here.
			static void SetWaterMaterialResolver(std::function<String(WaterType)> resolver);

			/// @brief Resolves a liquid type to its surface material asset name via the installed
			///			resolver.
			/// @param type The liquid type.
			/// @return The material asset name, or an empty string when no resolver is installed or
			///			no profile is authored for the type.
			/// @remark Exposed so tools can display the material a liquid will actually use rather
			///			than keeping a second copy of the lookup that could disagree with the mesh.
			[[nodiscard]] static String ResolveWaterMaterial(WaterType type);

			/// @brief Get the 8×8 water quad presence mask for a local tile.
			/// Each bit qx + qz*8 is 1 if the corresponding water quad is present.
			uint64 GetWaterQuadMask(uint32 localTileX, uint32 localTileY) const;

			/// @brief Overwrite the full 8×8 quad mask for a local tile.
			void SetWaterQuadMask(uint32 localTileX, uint32 localTileY, uint64 mask);

			/// @brief Set or clear a single water quad bit (qx, qz in [0..7]).
			void SetWaterQuadBit(uint32 localTileX, uint32 localTileY, uint32 qx, uint32 qz, bool hasWater);

			/// @brief Get the water surface height at a page-level outer vertex position.
			float GetWaterVertexHeight(uint32 pageVertX, uint32 pageVertZ) const;

			/// @brief Set the water surface height at a page-level outer vertex position.
			void SetWaterVertexHeight(uint32 pageVertX, uint32 pageVertZ, float height);

			/// @brief Get the water type for a local tile.
			WaterType GetWaterType(uint32 localTileX, uint32 localTileY) const;

			/// @brief Set the water type for a local tile.
			void SetWaterType(uint32 localTileX, uint32 localTileY, WaterType type);

			/// @brief Returns true if the tile has any active water quads.
			bool HasWater(uint32 localTileX, uint32 localTileY) const;

			/// @brief Remove all water quads from a local tile and reset its type.
			void ClearWater(uint32 localTileX, uint32 localTileY);

			/// @brief Get the material name used for all water in this page.
			const String& GetWaterMaterialName() const { return m_waterMaterialName; }

			/// @brief Whether this page's water carries river flow data.
			[[nodiscard]] bool HasWaterFlow() const { return !m_waterFlowUVs.empty(); }

			/// @brief Per-vertex river flow speed, one byte per outer vertex (0 = still, 255 = full).
			/// @return The speed grid, empty when the page has no flow data.
			[[nodiscard]] const std::vector<uint8>& GetWaterFlowSpeeds() const { return m_waterFlowSpeeds; }

			/// @brief Replaces this page's river flow. Does not rebuild the water mesh.
			/// @param uvs OuterVerticesPerPageSide² (u, v) pairs, u downstream and v across the river.
			/// @param speeds OuterVerticesPerPageSide² flow speeds (0..255).
			void SetWaterFlow(std::vector<float> uvs, std::vector<uint8> speeds);

			/// @brief Removes this page's river flow, so its water falls back to world UVs. Does not
			///	       rebuild the water mesh.
			void ClearWaterFlow();

			/// @brief Gets the river flow at an outer vertex.
			/// @param pageVertX Outer vertex x on the page.
			/// @param pageVertZ Outer vertex z on the page.
			/// @param u Receives the downstream coordinate.
			/// @param v Receives the across coordinate.
			/// @param speed Receives the flow speed (0..1).
			/// @return False if the page has no flow or the vertex is out of range.
			bool GetWaterFlow(uint32 pageVertX, uint32 pageVertZ, float& u, float& v, float& speed) const;

			/// @brief Set the material name used for all water in this page.
			void SetWaterMaterialName(const String& name);

			/// @brief Rebuild the water geometry render object. Must be called on the main thread.
			void RebuildWaterMesh();

			/// @brief Show or hide this page's water render object.
			/// @param visible True to render the page's water surface, false to hide it.
			void SetWaterVisible(bool visible);

			/// @brief Enable or disable minimap rendering mode for water.
			/// In minimap mode the water mesh is rebuilt with an opaque, solid-colour material that
			/// does not depend on the scene depth/refraction textures (which are not bound during a
			/// top-down bake), so water reliably shows up. Used by the distant-terrain colour bake; the
			/// minimap itself paints its water from the page data.
			/// @param enabled True to switch to minimap water rendering, false to restore normal water.
			/// @param includeOcean Whether ocean quads are drawn in minimap mode. The
			///        distant-terrain colour bake leaves them out, because the ocean is drawn
			///        to the horizon by its own renderer and the bake has to show the seabed. Ignored
			///        when enabled is false.
			void SetMinimapWaterMode(bool enabled, bool includeOcean = true);

			/// @brief Check if an inner vertex is marked as a hole
			/// @param localTileX Tile X coordinate (0-15)
			/// @param localTileY Tile Y coordinate (0-15)
			/// @param innerX Inner vertex X within tile (0-7)
			/// @param innerY Inner vertex Y within tile (0-7)
			/// @return True if the vertex is a hole
			bool IsHole(uint32 localTileX, uint32 localTileY, uint32 innerX, uint32 innerY) const;

			/// @brief Set or clear the hole flag for an inner vertex
			/// @param localTileX Tile X coordinate (0-15)
			/// @param localTileY Tile Y coordinate (0-15)
			/// @param innerX Inner vertex X within tile (0-7)
			/// @param innerY Inner vertex Y within tile (0-7)
			/// @param isHole True to mark as hole, false to mark as solid
			void SetHole(uint32 localTileX, uint32 localTileY, uint32 innerX, uint32 innerY, bool isHole);

			/// @brief Get the hole map for a specific tile
			/// @param localTileX Tile X coordinate (0-15)
			/// @param localTileY Tile Y coordinate (0-15)
			/// @return 64-bit hole map where each bit represents an inner vertex
			uint64 GetTileHoleMap(uint32 localTileX, uint32 localTileY) const;

		private:
			bool ReadMCWLChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCWQChunk(io::Reader &reader, uint32 header, uint32 size);
			bool ReadWaterFlowChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCVRChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCMTChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCVTChunk(io::Reader &reader, uint32 header, uint32 size);

			// Legacy v1 readers (273x273 grid), will be converted to new outer grid
			bool ReadMCVTChunkV1(io::Reader &reader, uint32 header, uint32 size);
			bool ReadMCNMChunkV1(io::Reader &reader, uint32 header, uint32 size);
			bool ReadMCVSChunkV1(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCNMChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCLYChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCTIChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCVTSubChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCVNSubChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCTNSubChunk(io::Reader &reader, uint32 header, uint32 size);
			// V2 inner vertex chunks
			bool ReadMCIVChunk(io::Reader &reader, uint32 header, uint32 size);
			bool ReadMCINChunk(io::Reader &reader, uint32 header, uint32 size);
			bool ReadMCISChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCHLChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCARChunk(io::Reader &reader, uint32 header, uint32 size);

			bool ReadMCVSChunk(io::Reader &reader, uint32 header, uint32 size);

		private:
			/// @brief Allocates every terrain and water array at its full size with blank defaults
			///        (height 0, normals up, white, base layer only, no holes, no water).
			void AllocateTerrainArrays();

			/// @brief Frees every terrain and water array (storage, not just contents).
			void ReleaseTerrainArrays();

			/// @brief Tells the terrain that data the ocean mask depends on changed.
			void NotifyOceanMaskChanged();

			/// @brief Marks the page as having unsaved changes and bumps the terrain's data revision
			///        (Terrain::NotifyDataChanged). Every edit of page data goes through here; loading does not.
			void MarkChanged();

			void UpdateBoundingBox();

			void UpdateMaterial();

		protected:
			bool IsValid() const override;

			bool OnReadFinished() override;

		private:
			typedef Grid<std::unique_ptr<Tile>> TileGrid;

			Terrain &m_terrain;
			SceneNode *m_pageNode;
			MaterialPtr m_material;
			TileGrid m_Tiles;

			std::vector<float> m_heightmap;
			std::vector<EncodedNormal8> m_normals;
			// Inner per-page vertex data for full editor precision
			std::vector<float> m_innerHeightmap;
			std::vector<EncodedNormal8> m_innerNormals;
			std::vector<uint32> m_innerColors;
			std::vector<MaterialPtr> m_materials;
			std::vector<uint32> m_layers;
			std::vector<uint16> m_tileZones;
			std::vector<uint32> m_colors;
			/// Hole data: one 64-bit value per tile (8x8 inner vertices)
			/// Each bit represents one inner vertex (1 = hole, 0 = solid)
			std::vector<uint64> m_holeMap;

			/// Water quad masks: one uint64 per tile (16x16). Bit (qx + qz*8) = 1 if that 8x8 sub-quad has water.
			std::vector<uint64> m_waterQuadMasks;
			/// Water vertex heights: one float per page outer vertex (129x129 = OuterVerticesPerPageSide^2).
			/// Indexed as pvx + pvz * OuterVerticesPerPageSide.
			std::vector<float> m_waterVertexHeights;
			/// Water types: one WaterType byte per tile (16x16), default None.
			std::vector<uint8> m_waterTypes;
			/// Optional material name applied to all water geometry in this page.
			String m_waterMaterialName;
			/// Optional river flow: flow-aligned water UVs per outer vertex (2 floats each) and a flow
			/// speed byte per outer vertex. Both empty when the water does not flow.
			std::vector<float> m_waterFlowUVs;
			std::vector<uint8> m_waterFlowSpeeds;
			/// Runtime render object for water quads (created on Load, destroyed on Destroy).
			ManualRenderObject* m_waterRenderObject{nullptr};
			/// When true, water is rebuilt with an opaque solid-colour material for minimap rendering.
			bool m_minimapWaterMode{false};
			/// Whether ocean quads are drawn in minimap water mode (see SetMinimapWaterMode).
			bool m_minimapIncludesOcean{true};
			/// True while the prepared page is an ocean placeholder (no page file, no terrain data).
			/// Written by PrepareParse (possibly on the streaming thread) before m_prepared is
			/// published, read on the main thread only after it.
			bool m_oceanPlaceholder{false};
			/// Resolves a liquid type to a material asset name. May be empty, in which case water
			/// falls back to the page's own material name.
			static std::function<String(WaterType)> ms_waterMaterialResolver;

			int32 m_x;
			int32 m_z;
			// Preparation state. Atomic because PrepareParse may run on a background streaming
			// thread while the main thread polls IsPrepared/IsPreparing (e.g. Destroy checks
			// IsPreparing to avoid tearing down a page mid-parse).
			std::atomic<bool> m_preparing;
			std::atomic<bool> m_prepared;

			/// @brief Material names parsed from the page file, resolved into m_materials on the
			///        main thread in FinalizePrepare (MaterialManager is not thread-safe).
			std::vector<String> m_pendingMaterialNames;

			/// @brief Whether the page file contained a material chunk (m_pendingMaterialNames then
			///        replaces the material array during FinalizePrepare).
			bool m_materialChunkParsed = false;
			bool m_loaded;
			bool m_changed{false};
			bool m_unloadRequested = false;
			bool m_innerHeightmapFromFile = false; ///< True if inner heights were loaded from the IVCM chunk (not derived).
			bool m_innerColorsFromFile = false;   ///< True if inner colours were loaded from the inner shading chunk (not derived).
			AABB m_boundingBox;

			/// @brief Linear cursor into the tile grid used by Load() to create one tile per call.
			/// @details Load() creates a single tile per invocation (spreading the cost across frames);
			///          the cursor lets each call resume where the previous one stopped instead of
			///          rescanning the whole grid from the start (which was O(TilesPerPage^2) per page).
			///          Reset whenever the tile grid is (re)created.
			uint32 m_loadCursor = 0;

			/// @brief Merged quarter-page render batches (only populated when the terrain has batch
			///        rendering enabled). Built once all tiles finished loading; the member tiles are
			///        excluded from individual rendering while these exist.
			std::vector<std::unique_ptr<TerrainBatch>> m_batches;

			/// @brief Quarters of the page whose render batches exist. Load() builds one per call.
			uint32 m_batchCursor = 0;

			/// @brief What BeginUnload() took out of the scene and ContinueUnload() has not freed yet.
			std::vector<std::unique_ptr<Tile>> m_retiredTiles;
			std::vector<std::unique_ptr<TerrainBatch>> m_retiredBatches;

		private:
			/// @brief Builds the merged render batches of a quarter of the page (see TerrainBatch) and excludes the
			///        member tiles from individual rendering. The batches are not part of the scene yet, so that the
			///        page shows up as a whole.
			void CreateTerrainBatches(uint32 quadX, uint32 quadY);
		};
	}
}

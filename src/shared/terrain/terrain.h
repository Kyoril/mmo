// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/grid.h"
#include "base/typedefs.h"
#include "math/vector3.h"
#include "math/vector4.h"

#include <memory>
#include <functional>
#include <unordered_set>
#include <vector>

#include "graphics/material.h"

#include "brush_stroke.h"
#include "constants.h"
#include "flatten_plane.h"
#include "terrain_region_snapshot.h"
#include "terrain_io/water_flow.h"


namespace mmo
{
	struct Ray;
	class SceneNode;
	class Scene;
	class Camera;

	namespace terrain
	{
		class Tile;
		class Page;

		typedef uint16 TileId;

		/// @brief Optional brush mask sampler used by Terrain::Paint.
		///
		/// Invoked once per affected terrain pixel with normalized coordinates (u, v) in the
		/// range [0, 1] spanning the brush's square footprint (side length = 2 * outerRadius,
		/// centered on the brush). It must return a multiplier in [0, 1] that is applied on top
		/// of the radial brush falloff, allowing an imported greyscale image to be used as a
		/// stencil/pattern for layer painting. Coordinates outside the footprint should return 0.
		using BrushMaskSampler = std::function<float(float u, float v)>;

		class Terrain final
		{
		public:
			/// @brief Constructs a new terrain instance.
			/// @param scene The scene to which the terrain belongs.
			/// @param camera The camera used for LOD calculations.
			/// @param width The width of the terrain in pages.
			/// @param height The height of the terrain in pages.
			explicit Terrain(Scene &scene, Camera *camera, uint32 width, uint32 height);
			
			/// @brief Destructor.
			~Terrain();

		public:
			/// @brief Prepares a page for loading by allocating resources.
			/// @param pageX The X coordinate of the page.
			/// @param pageY The Y coordinate of the page.
			void PreparePage(uint32 pageX, uint32 pageY);

			/// @brief Loads a page from disk and adds it to the terrain.
			/// @param pageX The X coordinate of the page.
			/// @param pageY The Y coordinate of the page.
			void LoadPage(uint32 pageX, uint32 pageY);

			/// @brief Unloads a page and frees its resources.
			/// @param pageX The X coordinate of the page.
			/// @param pageY The Y coordinate of the page.
			void UnloadPage(uint32 pageX, uint32 pageY);

			/// @brief Gets the height value at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The height value at the specified position.
			float GetAt(uint32 x, uint32 z);

			/// @brief Gets the slope at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The slope value at the specified position.
			float GetSlopeAt(uint32 x, uint32 z);

			/// @brief Gets the height at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The height value at the specified position.
			float GetHeightAt(uint32 x, uint32 z);

			/// @brief Gets the color value at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The color value at the specified position.
			uint32 GetColorAt(int x, int z);

			/// @brief Gets the layer information at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The layer information as a packed uint32 value.
			uint32 GetLayersAt(uint32 x, uint32 z) const;

			/// @brief Sets the layer value at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @param layer The layer index (0-3).
			/// @param value The layer value to set (0.0 to 1.0).
			void SetLayerAt(uint32 x, uint32 z, uint8 layer, float value) const;

			/// @brief Sets all four layer weights of a splat pixel at once, without renormalising.
			/// @details Mirrors the value into the neighbour pages that share the pixel on a page
			///          seam, exactly like SetLayerAt. Pages that are not prepared are skipped.
			/// @param x The global pixel X coordinate.
			/// @param z The global pixel Z coordinate.
			/// @param packed The packed weights, one byte per layer (layer 0 in the low byte).
			void SetLayersAt(uint32 x, uint32 z, uint32 packed) const;

			/// @brief Gets the value of a specific layer at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @param layer Layer index (0-3).
			/// @return Layer value as a float (0.0 to 1.0).
			[[nodiscard]] float GetLayerValueAt(float x, float z, uint8 layer) const;

			/// @brief Gets the base material of the terrain tile at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return The tile's base material, or nullptr if no loaded tile covers the position.
			[[nodiscard]] MaterialPtr GetBaseMaterialAt(float x, float z);

			/// @brief Gets the smoothly interpolated height at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return The interpolated height value, or zero where there is no surface.
			float GetSmoothHeightAt(float x, float z);

			/// @brief Gets the height of the surface as it is drawn, for things that have to stand on it.
			///
			/// GetSmoothHeightAt blends the four corners of a cell and leaves out its inner vertex. In a hollow or on a ridge
			/// that is off by decimetres.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return The height of the drawn surface, or zero where there is no surface.
			float GetSurfaceHeightAt(float x, float z);

			/// @brief Gets the smoothly interpolated height at a world position, reporting whether
			///        there is a surface there at all.
			///
			/// GetSmoothHeightAt answers zero both for genuinely flat ground at sea level and for
			/// a position off the map or over a page that has not streamed in. A caller that
			/// places something on the surface has to tell those apart, or it drops whatever it is
			/// placing to zero wherever the terrain simply is not resident yet.
			///
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @param outHeight Receives the interpolated height when there is a surface.
			/// @return True if a prepared page covers that position.
			bool TryGetSmoothHeightAt(float x, float z, float& outHeight);

			/// @brief Gets the position vector at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The position vector at the specified coordinate.
			Vector3 GetVectorAt(uint32 x, uint32 z);

			/// @brief Gets the smoothly interpolated normal at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return The interpolated normal vector.
			Vector3 GetSmoothNormalAt(float x, float z);

			/// @brief Gets the painted vertex colour at a world position, interpolated the way the
			///        terrain renders it.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return RGBA in 0..1, or opaque white where no prepared page covers the position.
			Vector4 GetSmoothColorAt(float x, float z);

			/// @brief Gets the tangent vector at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return The tangent vector at the specified coordinate.
			Vector3 GetTangentAt(uint32 x, uint32 z);

			/// @brief Gets the tile at a specific coordinate.
			/// @param x The X coordinate.
			/// @param z The Z coordinate.
			/// @return Pointer to the tile, or nullptr if not found.
			Tile *GetTile(int32 x, int32 z);

			/// @brief Gets the page at a specific coordinate.
			/// @param x The X coordinate of the page.
			/// @param z The Z coordinate of the page.
			/// @return Pointer to the page, or nullptr if not found.
			[[nodiscard]] Page *GetPage(uint32 x, uint32 z) const;

			/// @brief Invokes a callback for every tile of every currently loaded page.
			/// @details Pages that are not loaded are skipped, so the set of visited tiles
			///          changes as the world streams. Used by the editor to push a material
			///          parameter edit onto every tile instance sharing that material: each
			///          tile owns a private MaterialInstance whose parameters were COPIED from
			///          the parent, so editing the parent alone changes nothing on screen.
			/// @param callback Invoked once per loaded tile.
			void ForEachLoadedTile(const std::function<void(Tile&)>& callback);

			/// @brief Converts a world position to page indices.
			/// @param position The world position.
			/// @param x Output parameter for the page X index.
			/// @param y Output parameter for the page Y index.
			/// @return True if the position is within the terrain bounds, false otherwise.
			bool GetPageIndexByWorldPosition(const Vector3 &position, int32 &x, int32 &y) const;

			/// @brief Sets the visibility of the terrain.
			/// @param visible True to make the terrain visible, false to hide it.
			void SetVisible(bool visible) const;

			/// @brief Sets the visibility of the wireframe overlay.
			/// @param visible True to show the wireframe, false to hide it.
			void SetWireframeVisible(bool visible);

			/// @brief Checks if the wireframe overlay is visible.
			/// @return True if the wireframe is visible, false otherwise.
			bool IsWireframeVisible() const { return m_showWireframe; }

			/// @brief Sets the visibility of all water surfaces across the terrain.
			/// @details Applies to all currently loaded pages and is remembered so that pages
			///          streamed in later inherit the same visibility.
			/// @param visible True to render water surfaces, false to hide them.
			void SetWaterVisible(bool visible);

			/// @brief Checks whether water surfaces are visible.
			/// @return True if water is visible, false otherwise.
			[[nodiscard]] bool IsWaterVisible() const { return m_waterVisible; }

			/// @brief Gets the height of the open ocean surface.
			/// @details Ocean placeholder pages (pages without a page file) report water of type Ocean
			///          at this height everywhere, and the editor fills newly materialised pages with
			///          ocean up to it.
			/// @return The sea level in world units (constants::DefaultSeaLevel unless changed).
			[[nodiscard]] float GetSeaLevel() const { return m_seaLevel; }

			/// @brief Sets the height of the open ocean surface.
			/// @param seaLevel The sea level in world units.
			void SetSeaLevel(float seaLevel);

			/// @brief Tells the terrain whether the distant terrain has a stand-in for a page, which is drawn
			///        while the page is not loaded. The ocean mask then keeps the assumed ocean of that page
			///        off dry ground below the sea level of loaded pages beside it.
			/// @param x Page index along X.
			/// @param z Page index along Z.
			/// @param present Whether there is a stand-in now.
			void SetDistantStandIn(uint32 x, uint32 z, bool present);

			/// @brief Declares whether the ocean is drawn by a dedicated ocean renderer.
			/// @details When true, pages leave ocean quads out of their water render objects (other
			///          liquids are meshed as before), because the external renderer draws the ocean
			///          to the horizon from BuildOceanMask. Already loaded pages rebuild their water.
			///          Minimap-mode water (SetMinimapWaterMode) ignores this switch.
			/// @param external True if an external renderer draws the ocean. Default false.
			void SetOceanRenderedExternally(bool external);

			/// @brief Whether the ocean is drawn by a dedicated ocean renderer (see SetOceanRenderedExternally).
			[[nodiscard]] bool IsOceanRenderedExternally() const { return m_oceanRenderedExternally; }

			/// @brief Fills a camera-centred ocean mask window for the ocean renderer.
			/// @details One texel per water quad (ocean_mask::TexelSize world units), the window origin
			///          snapped to the quad grid. Two bytes per texel, rows along +Z:
			///          R = 255 where the ocean is drawn, else 0; G = depth below the sea level encoded
			///          over ocean_mask::DepthEncodeRange (0 where R is 0). Ocean placeholder pages,
			///          pages that are not prepared yet and positions off the map are open ocean
			///          (R = G = 255), apart from a strip beside low dry ground, see SetDistantStandIn; a
			///          prepared page draws ocean only on quads carrying Ocean water.
			///          See terrain/ocean_mask.h for the exact layout.
			/// @param centerX World X the window is centred on (typically the camera).
			/// @param centerZ World Z the window is centred on.
			/// @param texelsPerSide Window size in texels per side.
			/// @param outRG Receives texelsPerSide² * 2 bytes.
			/// @param outOriginX Receives the world X of the window's minimum corner.
			/// @param outOriginZ Receives the world Z of the window's minimum corner.
			/// @remark Main thread only. Cheap enough per frame, but GetOceanMaskRevision tells
			///         whether anything changed since the last build.
			void BuildOceanMask(float centerX, float centerZ, uint32 texelsPerSide, std::vector<uint8>& outRG, float& outOriginX, float& outOriginZ) const;

			/// @brief Gets a counter that changes whenever data the ocean mask depends on changes:
			///        a page became prepared or was destroyed, a placeholder was materialised, water or
			///        terrain heights were edited, or the sea level changed.
			/// @details Combined with the mask window origin it tells the ocean renderer whether it
			///          has to rebuild and re-upload the mask.
			[[nodiscard]] uint64 GetOceanMaskRevision() const { return m_oceanMaskRevision; }

			/// @brief Bumps the ocean mask revision. Called by pages when their data changes.
			void NotifyOceanMaskChanged() { ++m_oceanMaskRevision; }

			/// @brief Gets a counter that changes whenever terrain data is edited: heights, normals,
			///        vertex colours, splat weights, holes, areas, tile materials, water (mask, type,
			///        heights, flow, material), a materialised ocean placeholder, the sea level or the
			///        default material.
			/// @details The single hook is Page::MarkChanged, which every page data setter calls
			///          (SetSeaLevel and SetDefaultMaterial bump it directly), so every edit path is
			///          covered: brushes, region paste and fill, terrain undo, PCG apply/unapply, water
			///          tools, tile materials. Pages streaming in or out do not change it. Main thread only.
			[[nodiscard]] uint64 GetDataRevision() const { return m_dataRevision; }

			/// @brief Bumps the data revision. Called by Page::MarkChanged, SetSeaLevel and SetDefaultMaterial.
			void NotifyDataChanged() { ++m_dataRevision; }

			/// @brief Turns every prepared ocean placeholder page overlapping a world-space rectangle
			///        into a real, editable page (flat seabed constants::OceanSeabedDepth below the sea
			///        level, ocean water up to the sea level everywhere), building its tiles if loaded.
			/// @details Every terrain edit (brushes, holes, water, areas, region paste/capture, page
			///          colour fill) calls this for the area it touches, so editing over open ocean
			///          just works. Pages that are not prepared are left alone. Main thread only.
			/// @remark Declared const like the edit methods that call it: it changes pages, which the
			///         terrain owns by pointer, not the terrain object itself.
			void MaterializeOceanPages(float minX, float minZ, float maxX, float maxZ) const;

			/// Returns the global tile index x and y for the given world position. Global tile index means that 0,0 is the top left corner of the terrain,
			///	and that the maximum value for x and y is m_width * constants::TilesPerPage - 1 and m_height * constants::TilesPerPage - 1 respectively.
			bool GetTileIndexByWorldPosition(const Vector3 &position, int32 &x, int32 &y) const;

			/// @brief Converts a global tile index to a local tile index within a page.
			/// @param globalX The global tile X index.
			/// @param globalY The global tile Y index.
			/// @param localX Output parameter for the local tile X index.
			/// @param localY Output parameter for the local tile Y index.
			/// @return True if the conversion was successful, false otherwise.
			bool GetLocalTileIndexByGlobalTileIndex(int32 globalX, int32 globalY, int32 &localX, int32 &localY) const;

			/// @brief Gets the page index from a global tile index.
			/// @param globalX The global tile X index.
			/// @param globalY The global tile Y index.
			/// @param pageX Output parameter for the page X index.
			/// @param pageY Output parameter for the page Y index.
			/// @return True if the conversion was successful, false otherwise.
			bool GetPageIndexFromGlobalTileIndex(int32 globalX, int32 globalY, int32 &pageX, int32 &pageY) const;

			/// @brief Sets the base file name for terrain data files.
			/// @param name The base file name to use.
			void SetBaseFileName(const String &name);

			/// @brief Gets the base file name for terrain data files.
			/// @return The base file name.
			[[nodiscard]] const String &GetBaseFileName() const;

			/// @brief Gets the asset path of a page's full-resolution data file (.tile).
			[[nodiscard]] String GetPageFilename(uint32 x, uint32 z) const;

			/// @brief Gets the asset path of a page's baked distant-terrain geometry (.tlod).
			[[nodiscard]] String GetPageLodFilename(uint32 x, uint32 z) const;

			/// @brief Gets the asset path of a page's baked distant-terrain colour texture (.htex).
			[[nodiscard]] String GetPageLodTextureFilename(uint32 x, uint32 z) const;

			/// @brief Gets the default material used for terrain rendering.
			/// @return The default material.
			[[nodiscard]] MaterialPtr GetDefaultMaterial() const;

			/// @brief Sets the default material used for terrain rendering.
			/// @param material The material to set as default.
			void SetDefaultMaterial(MaterialPtr material);

			/// @brief Enables or disables level of detail (LOD) for the terrain.
			/// @param enabled True to enable LOD, false to disable it.
			void SetLodEnabled(bool enabled);
			
			/// @brief Checks if level of detail (LOD) is enabled.
			/// @return True if LOD is enabled, false otherwise.
			bool IsLodEnabled() const;

			/// @brief Enables or disables GPU occlusion culling for terrain tiles.
			/// @param enabled True to enable occlusion culling, false to disable.
			void SetOcclusionCullingEnabled(bool enabled);

			/// @brief Checks if GPU occlusion culling is enabled for terrain tiles.
			/// @return True if occlusion culling is enabled, false otherwise.
			bool IsOcclusionCullingEnabled() const { return m_occlusionCullingEnabled; }

			/// @brief Enables or disables merged batch rendering (quarter-page draw calls instead of
			///        per-tile draw calls). Must be set before pages are loaded; loaded pages build
			///        their batches when all tiles finish loading. Default off (the world editor
			///        keeps the per-tile path so terrain editing works unchanged).
			void SetBatchRenderingEnabled(const bool enabled) { m_batchRenderingEnabled = enabled; }

			/// @brief Whether merged batch rendering is enabled.
			bool IsBatchRenderingEnabled() const { return m_batchRenderingEnabled; }
			
			/// @brief Sets the visibility of debug LOD information.
			/// @param visible True to show debug LOD information, false to hide it.
			void SetDebugLodIsVisible(bool visible);
			
			/// @brief Checks if debug LOD information is visible.
			/// @return True if debug LOD is visible, false otherwise.
			bool IsDebugLodVisible() const;

			/// @brief Gets the scene to which this terrain belongs.
			/// @return Reference to the scene.
			[[nodiscard]] Scene &GetScene() const;

			/// @brief Gets the scene node that represents this terrain.
			/// @return Pointer to the scene node.
			[[nodiscard]] SceneNode *GetNode() const;

			/// @brief Gets the width of the terrain in pages.
			/// @return The width in pages.
			[[nodiscard]] uint32 GetWidth() const;

			/// @brief Gets the height of the terrain in pages.
			/// @return The height in pages.
			[[nodiscard]] uint32 GetHeight() const;

			/// @brief Sets the scene query flags for tiles.
			/// @param mask The query flags mask to set.
			void SetTileSceneQueryFlags(uint32 mask);

			/// @brief Gets the scene query flags for tiles.
			/// @return The query flags mask.
			[[nodiscard]] uint32 GetTileSceneQueryFlags() const { return m_tileSceneQueryFlags; }

			/// @brief Result structure for ray intersection tests.
			struct RayIntersectsResult
			{
				Tile *tile;
				Vector3 position;
			};

			/// @brief Tests if a ray intersects with the terrain.
			/// @param ray The ray to test.
			/// @return A pair containing a boolean indicating if there was an intersection, and the result structure with intersection details.
			std::pair<bool, RayIntersectsResult> RayIntersects(const Ray &ray);

			/// @brief Converts world coordinates to terrain vertex indices.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @param vertexX Output parameter for the vertex X index.
			/// @param vertexZ Output parameter for the vertex Z index.
			static void GetTerrainVertex(float x, float z, uint32 &vertexX, uint32 &vertexZ);

			/// @brief Deforms the terrain by raising or lowering it in a brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param power The strength of the deformation effect.
			void Deform(const BrushStroke& stroke, float innerRadius, float outerRadius, float power);

			/// @brief Smooths the terrain height in a brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param power The strength of the smoothing effect.
			void Smooth(const BrushStroke& stroke, float innerRadius, float outerRadius, float power);

			/// @brief Drives the terrain in a brush area toward a reference plane.
			///
			/// The plane replaces the single target height this used to take. A level plane
			/// behaves exactly as that did; a sloped one produces a ramp in the same stroke,
			/// because every vertex resolves against the plane's height at its own position
			/// rather than against one shared number.
			///
			/// @param stroke The swept brush footprint.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param power The strength of the flattening effect.
			/// @param plane The reference plane to drive the terrain toward.
			/// @param mode Whether the brush may only raise, only lower, or do both.
			/// @param hard True to land on the plane in a single pass at full brush strength
			///             instead of easing toward it over the time the brush dwells.
			void Flatten(const BrushStroke& stroke, float innerRadius, float outerRadius, float power,
				const FlattenPlane& plane, flatten_mode::Type mode, bool hard);


			/// @brief Applies Perlin noise-based height displacement in a brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param amplitude Peak height displacement per application.
			/// @param frequency Spatial frequency of the noise pattern.
			/// @param octaves Number of fBm octave layers.
			/// @param persistence Amplitude multiplier per octave (e.g. 0.5).
			void ApplyNoise(const BrushStroke& stroke, float innerRadius, float outerRadius, float amplitude, float frequency, int octaves, float persistence);

			/// @brief Applies a single height stamp: every vertex inside the brush circle gets
			///        heights += maskSampler(u, v) * heightScale, where (u, v) span the square
			///        footprint of side 2*outerRadius (same mask mapping as Paint). There is no
			///        radial falloff — the mask fully defines the shape. Negative heightScale carves.
			void Stamp(float brushCenterX, float brushCenterZ, float outerRadius, float heightScale, const BrushMaskSampler& maskSampler);

			/// @brief Paints a texture layer on the terrain in a brush area.
			/// @param layer The layer index (0-3) to paint.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param power The strength of the painting effect.
			/// @param maskSampler Optional brush mask. When non-null, its return value modulates the
			///        radial brush falloff per pixel, letting an imported image act as a paint stencil.
			void Paint(uint8 layer, const BrushStroke& stroke, float innerRadius, float outerRadius, float power, const BrushMaskSampler* maskSampler = nullptr);

			/// @brief Colors the terrain vertices in a brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param power The strength of the coloring effect.
			/// @param color The color to apply as a packed uint32 value.
			void Color(const BrushStroke& stroke, float innerRadius, float outerRadius, float power, uint32 color);

			/// @brief Gets the inner (cell-center) vertex height at global inner indices.
			/// @param ix Global inner vertex X index in [0, width * (OuterVerticesPerPageSide-1) - 1].
			/// @param iz Global inner vertex Z index.
			/// @return The inner vertex height, or 0.0f if out of bounds / page not prepared.
			[[nodiscard]] float GetInnerHeightAt(int32 ix, int32 iz) const;

			/// @brief Sets the inner (cell-center) vertex height at global inner indices.
			void SetInnerHeightAt(int32 ix, int32 iz, float height) const;

			/// @brief Returns whether the inner vertex at global inner indices is a terrain hole.
			[[nodiscard]] bool IsHoleAtInnerVertex(int32 ix, int32 iz) const;

			/// @brief Sets or clears the hole flag of the inner vertex at global inner indices.
			void SetHoleAtInnerVertex(int32 ix, int32 iz, bool hole) const;

			/// @brief Captures every terrain channel (heights, colors, splats, holes, area IDs)
			///        inside the given vertex rect. The rect is clamped to terrain bounds.
			/// @return The captured snapshot; IsValid() is false if the clamped rect is empty.
			TerrainRegionSnapshot CaptureRegion(const region_math::VertexRect& rect);

			/// @brief Hard-replaces terrain content at the destination with the snapshot.
			///        Writes are clipped at terrain bounds. Area IDs are written only for
			///        destination tiles fully covered by the pasted rect. Ends with a single
			///        UpdateTiles / UpdateTileCoverage refresh over the affected region.
			/// @param heightOffset Uniform offset added to every pasted height value.
			void ApplyRegion(const TerrainRegionSnapshot& snapshot, int32 destMinVertX, int32 destMinVertZ, float heightOffset = 0.0f);

			/// @brief Fills a region as if it were cut out: interior heights are Coons-patch
			///        interpolated from the rect's border vertices, inner vertices are regenerated,
			///        splat coverage is cleared to the base material, vertex colors reset to white
			///        and holes removed. Area IDs are left unchanged. Border vertices are untouched.
			void FillRegionFromEdges(const region_math::VertexRect& rect);

			/// @brief Sets the height at a specific coordinate.
			/// @param x The X coordinate.
			/// @param y The Y coordinate.
			/// @param height The height value to set.
			void SetHeightAt(int x, int y, float height) const;

			/// @brief Sets the color at a specific coordinate.
			/// @param x The X coordinate.
			/// @param y The Y coordinate.
			/// @param color The color value to set.
			void SetColorAt(int x, int y, uint32 color) const;

			/// @brief Updates the inner vertices in a specified region.
			/// @param fromX The starting X coordinate.
			/// @param fromZ The starting Z coordinate.
			/// @param toX The ending X coordinate.
			/// @param toZ The ending Z coordinate.
			void UpdateInnerVertices(int fromX, int fromZ, int toX, int toZ);

			/// @brief Sets the navigation area at a world position.
			/// @param position The world position.
			/// @param area The area ID to set.
			void SetArea(const Vector3 &position, uint32 area) const;

			/// @brief Sets the navigation area for a specific tile.
			/// @param globalTileX The global tile X index.
			/// @param globalTileY The global tile Y index.
			/// @param area The area ID to set.
			void SetAreaForTile(uint32 globalTileX, uint32 globalTileY, uint32 area) const;

			/// @brief Gets the navigation area at a world position.
			/// @param position The world position.
			/// @return The area ID at the specified position.
			[[nodiscard]] uint32 GetArea(const Vector3 &position) const;

			/// @brief Gets the area at a world position, distinguishing "no area" from "not loaded".
			/// @param position The world position.
			/// @param outArea Receives the area id, 0 when none is painted or the position is
			///        outside the terrain.
			/// @return False while the page under the position is not prepared yet; callers should
			///         keep their previous area instead of treating the position as area 0.
			[[nodiscard]] bool TryGetArea(const Vector3 &position, uint32 &outArea) const;

			/// @brief Gets the navigation area for a specific tile.
			/// @param globalTileX The global tile X index.
			/// @param globalTileY The global tile Y index.
			/// @return The area ID for the specified tile.
			[[nodiscard]] uint32 GetAreaForTile(uint32 globalTileX, uint32 globalTileY) const;

			/// @brief Sets the material used for wireframe rendering.
			/// @param wireframeMaterial The wireframe material to set.
			void SetWireframeMaterial(const MaterialPtr &wireframeMaterial);

			/// @brief Gets the material used for wireframe rendering.
			/// @return The wireframe material.
			[[nodiscard]] const MaterialPtr &GetWireframeMaterial() const { return m_wireframeMaterial; }

			/// @brief Replaces every vertex colour of one page with a single colour.
			///
			/// Both the outer and the inner vertex grids are filled, so the page ends up flat in
			/// colour. Vertices on a page seam exist once per page, so filling one page leaves a
			/// hard colour edge against an unfilled neighbour — which is what filling a single
			/// page means.
			/// @param position World position identifying the page to fill.
			/// @param color The colour to apply, in the same packed form as GetColorAt returns.
			/// @return True if a resident page was found and filled.
			bool FillPageColor(const Vector3& position, uint32 color) const;

			/// @brief Add or remove terrain holes in a circular brush area
			/// @param brushCenterX World X position of brush center
			/// @param brushCenterZ World Z position of brush center
			/// @param radius Radius of the brush
			/// @param addHole True to add holes, false to remove holes
			void PaintHoles(const BrushStroke& stroke, float radius, bool addHole);

			/// @brief Check if a world position is over a terrain hole
			/// @param x World X position
			/// @param z World Z position
			/// @return True if the position is over a hole, false otherwise
			[[nodiscard]] bool IsHoleAt(float x, float z) const;

			/// @brief Paint water on terrain tiles within a circular brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param radius Brush radius in world units.
			/// @param waterHeight The water surface height to set on painted tiles.
			/// @param type The liquid type to paint (Water/Ocean/Lava/Slime).
			void FillWater(float brushCenterX, float brushCenterZ, float radius, float waterHeight, WaterType type);

			/// @brief Remove water from terrain tiles within a circular brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param radius Brush radius in world units.
			void EraseWater(float brushCenterX, float brushCenterZ, float radius);

			/// @brief Raise the water height on tiles within a circular brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param radius Brush radius in world units.
			/// @param amount Height delta to add per call (positive raises water).
			void RaiseWater(float brushCenterX, float brushCenterZ, float radius, float amount);

			/// @brief Lower the water height on tiles within a circular brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param radius Brush radius in world units.
			/// @param amount Height delta to subtract per call.
			void LowerWater(float brushCenterX, float brushCenterZ, float radius, float amount);

			/// @brief Set all water vertex heights within a circular brush area to a fixed value.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param radius Brush radius in world units.
			/// @param height The target height.
			void FlattenWater(float brushCenterX, float brushCenterZ, float radius, float height);

			/// @brief Apply a directional height ramp to water vertices along a line segment.
			/// Vertices within @p radius of the segment get heights interpolated between
			/// @p startHeight (at the start point) and @p endHeight (at the end point).
			/// @param startX World X of the ramp start.
			/// @param startZ World Z of the ramp start.
			/// @param endX   World X of the ramp end.
			/// @param endZ   World Z of the ramp end.
			/// @param radius Perpendicular influence radius around the ramp line.
			/// @param startHeight Height applied at the start point.
			/// @param endHeight   Height applied at the end point.
			void RampWater(float startX, float startZ, float endX, float endZ, float radius, float startHeight, float endHeight);

			/// @brief Get the water surface height at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return The bilinearly interpolated water height, or 0.0f if outside terrain bounds.
			[[nodiscard]] float GetWaterHeightAtWorldPos(float x, float z) const;

			/// @brief Gets the river flow speed at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return Normalized flow speed in [0, 1]; 0 off the map, without a page, or without flow data.
			[[nodiscard]] float GetWaterFlowSpeedAtWorldPos(float x, float z) const;

			/// @brief Returns true if there is water at the given world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @remark Always prefer this over testing GetWaterHeightAtWorldPos against 0. The water
			///			height grid is zero-initialised on every page, so a height of 0 does not
			///			distinguish "surface at sea level" from "no water at all".
			[[nodiscard]] bool HasWaterAtWorldPos(float x, float z) const;

			/// @brief Gets the liquid type at a world position.
			/// @param x World X coordinate.
			/// @param z World Z coordinate.
			/// @return The liquid type of the tile containing the position, or WaterType::None when
			///			the position lies outside the terrain, its page is not loaded, or the sub-quad
			///			under it carries no water.
			[[nodiscard]] WaterType GetWaterTypeAtWorldPos(float x, float z) const;

			/// @brief Set the water material name for all pages within a circular brush area.
			/// @param brushCenterX World X position of the brush center.
			/// @param brushCenterZ World Z position of the brush center.
			/// @param radius Brush radius in world units.
			/// @param materialName The asset path of the material to assign.
			void SetWaterMaterial(float brushCenterX, float brushCenterZ, float radius, const String& materialName);

			/// @brief Result of ApplyWaterFlow.
			struct WaterFlowResult
			{
				/// @brief Pages that received new flow.
				uint32 pagesWritten = 0;

				/// @brief Pages whose flow was removed because no path reaches them any more.
				uint32 pagesCleared = 0;
			};

			/// @brief Recomputes river flow from the given paths on every page with water within their
			///	       reach, and removes it from pages only the previous paths reached.
			/// @param paths The river paths (downstream order); each water vertex follows the nearest.
			/// @param settings Flow settings for paths.
			/// @param previousPaths The paths of the last apply. Pages they reached that paths no longer
			///	       reach lose their flow. Pages neither set reaches are left as they are.
			/// @param previousSettings Flow settings for previousPaths.
			/// @param riverMaterialName Water material given to every page that receives flow (the
			///	       flow only shows with a material that reads it). Empty leaves materials alone.
			/// @param onlyChanged Leaves a page alone that already has flow and gets the same one from both sets of
			///	       paths. previousPaths must then be all paths of before, not only the ones that go.
			/// @remark Pages out of the streamed range are prepared (their data read, nothing rendered)
			///	        so a long river is written in full; they are saved with the other changed pages.
			WaterFlowResult ApplyWaterFlow(const std::vector<terrain_io::water_flow::FlowPath>& paths, const terrain_io::water_flow::FlowSettings& settings,
				const std::vector<terrain_io::water_flow::FlowPath>& previousPaths, const terrain_io::water_flow::FlowSettings& previousSettings,
				const String& riverMaterialName, bool onlyChanged = false);

			/// @brief Removes river flow from every page touched by a circular area.
			/// @return The number of pages whose flow was removed.
			uint32 ClearWaterFlow(float centerX, float centerZ, float radius);

			/// @brief Updates tiles in a specified region.
			/// @param fromX The starting X coordinate.
			/// @param fromZ The starting Z coordinate.
			/// @param toX The ending X coordinate.
			/// @param toZ The ending Z coordinate.
			void UpdateTiles(int fromX, int fromZ, int toX, int toZ);

			/// @brief Notifies the terrain of the current camera world position.
			/// @details When the camera jumps more than sqrt(kCameraJumpThresholdSq) world units in a
			///          single frame (e.g. building exit, teleport), all tile occlusion state is reset
			///          so tiles that were occluded inside an interior re-appear immediately.
			/// @param pos The current camera world position.
			void NotifyCameraPosition(const Vector3& pos);

		private:
			/// @brief Materialises the ocean placeholders among the pages in an inclusive page index
			///        range (clamped to the terrain). See MaterializeOceanPages.
			void MaterializeOceanPagesInRange(int32 minPageX, int32 minPageZ, int32 maxPageX, int32 maxPageZ) const;

			/// @brief Materialises the ocean placeholders touched by an inclusive rectangle of a global
			///        grid whose pages are cellsPerPage cells wide (outer vertices: 128, splat pixels:
			///        PixelsPerPage - 1), including the neighbours sharing its seam samples, which the
			///        edit methods mirror into both pages.
			void MaterializeOceanPagesForGrid(int32 minX, int32 minZ, int32 maxX, int32 maxZ, int32 cellsPerPage) const;

			/// @brief Looks up the navigation area for a specific tile without falling back to 0.
			/// @param globalTileX The global tile X index.
			/// @param globalTileY The global tile Y index.
			/// @param outArea Receives the area id; set to 0 up front and only updated on success.
			/// @return False if the page owning the tile is null or not prepared yet, true otherwise.
			[[nodiscard]] bool TryGetAreaForTile(uint32 globalTileX, uint32 globalTileY, uint32 &outArea) const;

			/// @brief Updates tile coverage information in a specified region.
			/// @param fromX The starting X coordinate.
			/// @param fromZ The starting Z coordinate.
			/// @param toX The ending X coordinate.
			/// @param toZ The ending Z coordinate.
			void UpdateTileCoverage(int fromX, int fromZ, int toX, int toZ) const;

			/// @brief Applies a brush operation to terrain vertices.
			/// @tparam GetBrushIntensity Functor type for calculating brush intensity.
			/// @tparam VertexFunction Functor type for applying vertex modifications.
			/// @param stroke The swept footprint. Use BrushStroke::At for a stationary brush.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param updateTiles True to update tiles after applying the brush.
			/// @param getBrushIntensity Functor that calculates brush intensity based on distance.
			/// @param vertexFunction Functor that modifies vertices.
			template <typename GetBrushIntensity, typename VertexFunction>
			void TerrainVertexBrush(const BrushStroke &stroke, float innerRadius, float outerRadius, bool updateTiles, const GetBrushIntensity &getBrushIntensity, const VertexFunction &vertexFunction)
			{
				// Convert the stroke's bounds from world space to *global* vertex indices
				// We'll do it by shifting the range so that x=0 => left edge of the terrain
				// and x = m_width*(OuterVerticesPerPageSide-1)*scale => right edge.

				const float halfTerrainWidth = (m_width * constants::PageSize) * 0.5f;
				const float halfTerrainHeight = (m_height * constants::PageSize) * 0.5f;

				// scale = pageSize / (OuterVerticesPerPageSide - 1)
				constexpr float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));

				// Move the stroke's bounds from [-halfTerrain, +halfTerrain] into [0, totalWidthInVertices]
				const float globalMinX = (stroke.MinX() + halfTerrainWidth) / scale;
				const float globalMaxX = (stroke.MaxX() + halfTerrainWidth) / scale;
				const float globalMinZ = (stroke.MinZ() + halfTerrainHeight) / scale;
				const float globalMaxZ = (stroke.MaxZ() + halfTerrainHeight) / scale;

				// Compute min/max vertex indices in global index space (floor, ceil, clamp)
				int minVertX = static_cast<int>(std::floor(globalMinX - (outerRadius / scale)));
				int maxVertX = static_cast<int>(std::ceil(globalMaxX + (outerRadius / scale)));
				minVertX = std::max(0, minVertX);
				maxVertX = std::min<int>(maxVertX, m_width * (constants::OuterVerticesPerPageSide - 1));

				int minVertZ = static_cast<int>(std::floor(globalMinZ - (outerRadius / scale)));
				int maxVertZ = static_cast<int>(std::ceil(globalMaxZ + (outerRadius / scale)));
				minVertZ = std::max(0, minVertZ);
				maxVertZ = std::min<int>(maxVertZ, m_height * (constants::OuterVerticesPerPageSide - 1));

				// Open ocean has no terrain to edit: turn the placeholder pages under the brush into
				// real pages first (no-op everywhere else).
				MaterializeOceanPagesForGrid(minVertX, minVertZ, maxVertX, maxVertZ, static_cast<int32>(constants::OuterVerticesPerPageSide - 1));

				// Loop over each outer vertex that could be within the outer radius
				for (int vx = minVertX; vx <= maxVertX; vx++)
				{
					for (int vz = minVertZ; vz <= maxVertZ; vz++)
					{
						// Convert these vertex indices back to world positions
						float worldX, worldZ;
						GetGlobalVertexWorldPosition(vx, vz, &worldX, &worldZ);

						// Compute distance to the swept brush footprint
						const float dist = stroke.DistanceTo(worldX, worldZ);

						// Determine if this vertex is within the brush area
						if (dist <= outerRadius)
						{
							// Compute a weight factor for the current terrain vertex based on the brush center, inner and outer radius and so on
							const float factor = getBrushIntensity(dist, innerRadius, outerRadius);
							vertexFunction(vx, vz, factor);
						}
					}
				}

				// Also process inner vertices (cell-centered between outer vertices)
				// Inner vertices are at indices 0-127 in each dimension per page (not 0-128 like outer)
				// In global space, inner vertex (ix, iz) is positioned between outer vertices (ix, iz) and (ix+1, iz+1)
				const int minInnerX = std::max(0, minVertX - 1);
				const int maxInnerX = std::min(static_cast<int>(m_width * (constants::OuterVerticesPerPageSide - 1) - 1), maxVertX);
				const int minInnerZ = std::max(0, minVertZ - 1);
				const int maxInnerZ = std::min(static_cast<int>(m_height * (constants::OuterVerticesPerPageSide - 1) - 1), maxVertZ);

				for (int ix = minInnerX; ix < maxInnerX; ix++)
				{
					for (int iz = minInnerZ; iz < maxInnerZ; iz++)
					{
						// Inner vertex (ix, iz) is positioned at the center of the quad formed by
						// outer vertices (ix, iz), (ix+1, iz), (ix, iz+1), (ix+1, iz+1)
						float v0x, v0z, v1x, v1z, v2x, v2z, v3x, v3z;
						GetGlobalVertexWorldPosition(ix, iz, &v0x, &v0z);
						GetGlobalVertexWorldPosition(ix + 1, iz, &v1x, &v1z);
						GetGlobalVertexWorldPosition(ix, iz + 1, &v2x, &v2z);
						GetGlobalVertexWorldPosition(ix + 1, iz + 1, &v3x, &v3z);

						// Compute inner vertex position as average of 4 surrounding outer vertices
						float worldX = (v0x + v1x + v2x + v3x) * 0.25f;
						float worldZ = (v0z + v1z + v2z + v3z) * 0.25f;

						// Compute distance to the swept brush footprint
						const float dist = stroke.DistanceTo(worldX, worldZ);

						// Determine if this inner vertex is within the brush area
						if (dist <= outerRadius)
						{
							// Compute a weight factor for the current inner vertex
							const float factor = getBrushIntensity(dist, innerRadius, outerRadius);

							// We need to encode inner vertices specially since they're not in the outer grid
							// Use a sentinel value: negative indices indicate an inner vertex
							// Inner vertex at (ix, iz) is encoded as (-(ix+1), -(iz+1))
							const int32 innerVx = -(ix + 1);
							const int32 innerVz = -(iz + 1);
							vertexFunction(innerVx, innerVz, factor);
						}
					}
				}

				if (updateTiles)
				{
					UpdateTiles(minVertX, minVertZ, maxVertX, maxVertZ);
				}
			}

			/// @brief Applies a brush operation to terrain pixels.
			/// @tparam GetBrushIntensity Functor type for calculating brush intensity.
			/// @tparam PixelFunction Functor type for applying pixel modifications.
			/// @param stroke The swept footprint. Use BrushStroke::At for a stationary brush.
			/// @param innerRadius The inner radius of the brush where full effect is applied.
			/// @param outerRadius The outer radius of the brush where effect fades out.
			/// @param updateTiles True to update tiles after applying the brush.
			/// @param getBrushIntensity Functor that calculates brush intensity based on distance.
			/// @param pixelFunction Functor that modifies pixels.
			template <typename GetBrushIntensity, typename PixelFunction>
			void TerrainPixelBrush(const BrushStroke &stroke, float innerRadius, float outerRadius, bool updateTiles, const GetBrushIntensity &getBrushIntensity, const PixelFunction &pixelFunction)
			{
				// Convert the stroke's bounds from world space to *global* vertex indices
				// We'll do it by shifting the range so that x=0 => left edge of the terrain
				// and x = m_width*(PixelsPerPage-1)*scale => right edge.

				const float halfTerrainWidth = (m_width * constants::PageSize) * 0.5f;
				const float halfTerrainHeight = (m_height * constants::PageSize) * 0.5f;

				// scale = pageSize / (PixelsPerPage - 1)
				constexpr float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::PixelsPerPage - 1));

				// Move the stroke's bounds from [-halfTerrain, +halfTerrain] into [0, totalWidthInVertices]
				const float globalMinX = (stroke.MinX() + halfTerrainWidth) / scale;
				const float globalMaxX = (stroke.MaxX() + halfTerrainWidth) / scale;
				const float globalMinZ = (stroke.MinZ() + halfTerrainHeight) / scale;
				const float globalMaxZ = (stroke.MaxZ() + halfTerrainHeight) / scale;

				// Compute min/max vertex indices in global index space (floor, ceil, clamp)
				int minVertX = static_cast<int>(std::floor(globalMinX - (outerRadius / scale)));
				int maxVertX = static_cast<int>(std::ceil(globalMaxX + (outerRadius / scale)));
				minVertX = std::max(0, minVertX);
				maxVertX = std::min<int>(maxVertX, m_width * (constants::PixelsPerPage - 1));

				int minVertZ = static_cast<int>(std::floor(globalMinZ - (outerRadius / scale)));
				int maxVertZ = static_cast<int>(std::ceil(globalMaxZ + (outerRadius / scale)));
				minVertZ = std::max(0, minVertZ);
				maxVertZ = std::min<int>(maxVertZ, m_height * (constants::PixelsPerPage - 1));

				// Open ocean has no splat layers to paint: turn the placeholder pages under the brush
				// into real pages first (no-op everywhere else).
				MaterializeOceanPagesForGrid(minVertX, minVertZ, maxVertX, maxVertZ, static_cast<int32>(constants::PixelsPerPage - 1));

				// Loop over each vertex that could be within the outer radius
				for (int vx = minVertX; vx <= maxVertX; vx++)
				{
					for (int vz = minVertZ; vz <= maxVertZ; vz++)
					{
						// Convert these vertex indices back to world positions
						float worldX, worldZ;
						GetGlobalPixelWorldPosition(vx, vz, &worldX, &worldZ);

						// Compute distance to the swept brush footprint
						const float dist = stroke.DistanceTo(worldX, worldZ);

						// Determine if this vertex is within the brush area
						if (dist <= outerRadius)
						{
							// Compute a weight factor for the current terrain vertex based on the brush center, inner and outer radius and so on
							const float factor = getBrushIntensity(dist, innerRadius, outerRadius);
							pixelFunction(vx, vz, factor);
						}
					}
				}

				if (updateTiles)
				{
					UpdateTileCoverage(minVertX, minVertZ, maxVertX, maxVertZ);
				}
			}

			/// @brief Converts global pixel coordinates to world position.
			/// @param x The pixel X coordinate.
			/// @param y The pixel Y coordinate.
			/// @param out_x Optional output parameter for world X position.
			/// @param out_z Optional output parameter for world Z position.
			void GetGlobalPixelWorldPosition(int x, int y, float *out_x = nullptr, float *out_z = nullptr) const;

			/// @brief Converts global vertex coordinates to world position.
			/// @param x The vertex X coordinate.
			/// @param y The vertex Y coordinate.
			/// @param out_x Optional output parameter for world X position.
			/// @param out_z Optional output parameter for world Z position.
			void GetGlobalVertexWorldPosition(int x, int y, float *out_x = nullptr, float *out_z = nullptr) const;

			/// @brief Tests if a ray intersects with an axis-aligned bounding box.
			/// @param ray The ray to test.
			/// @param tmin Output parameter for the minimum intersection distance.
			/// @param tmax Output parameter for the maximum intersection distance.
			/// @return True if the ray intersects the AABB, false otherwise.
			bool RayAABBIntersection(const Ray &ray, float &tmin, float &tmax) const;

			/// @brief Tests if a ray intersects with a triangle.
			/// @param ray The ray to test.
			/// @param v0 First vertex of the triangle.
			/// @param v1 Second vertex of the triangle.
			/// @param v2 Third vertex of the triangle.
			/// @param t Output parameter for the intersection distance.
			/// @param intersectionPoint Output parameter for the intersection point.
			/// @return True if the ray intersects the triangle, false otherwise.
			static bool RayTriangleIntersection(const Ray &ray, const Vector3 &v0, const Vector3 &v1, const Vector3 &v2, float &t, Vector3 &intersectionPoint);

			/// @brief Gets the height value at a specific grid point.
			/// @param gridX The grid X coordinate.
			/// @param gridZ The grid Z coordinate.
			/// @return The height value at the specified grid point.
			[[nodiscard]] float GetHeightAtGridPoint(int gridX, int gridZ) const;

		private:
			friend class Tile;

			typedef Grid<std::unique_ptr<Page>> Pages;

			Pages m_pages;
			String m_baseFileName;
			Scene &m_scene;
			SceneNode *m_terrainNode;
			Camera *m_camera;
			uint32 m_width;
			uint32 m_height;
			int32 m_lastX;
			int32 m_lastZ;
			uint32 m_tileSceneQueryFlags = 0;
			bool m_lodEnabled { true };
			bool m_batchRenderingEnabled { false };
			bool m_debugLod { false };
			MaterialPtr m_defaultMaterial;
			bool m_showWireframe = false;
			bool m_waterVisible = true;
			float m_seaLevel = constants::DefaultSeaLevel;
			bool m_oceanRenderedExternally = false;
			uint64 m_oceanMaskRevision = 1;

			/// Pages the distant terrain has a stand-in for, as x | (z << 16).
			std::unordered_set<uint32> m_distantStandIns;
			uint64 m_dataRevision = 1;
			MaterialPtr m_wireframeMaterial;
			bool m_occlusionCullingEnabled { true };

			/// @brief Camera position from the previous NotifyCameraPosition call.
			Vector3 m_lastCameraPosition;

			/// @brief Camera position at the last occlusion-state reset. Used to detect gradual
			///        transitions (e.g. walking through a building door) that don't produce a
			///        single large per-frame displacement but do cross a meaningful distance.
			Vector3 m_lastResetCameraPosition;

			/// @brief True once NotifyCameraPosition has been called at least once.
			///        Prevents false jump detection on the very first frame.
			bool m_cameraPositionInitialized = false;

			/// @brief Squared distance threshold above which a per-frame camera displacement is
			///        treated as an instantaneous jump (teleport). sqrt(2500) = 50 world units.
			static constexpr float kCameraJumpThresholdSq = 2500.0f;

			/// @brief Squared distance threshold for cumulative displacement from the last reset
			///        anchor. Covers gradual building-door exits (~5-10 unit walk-through) as
			///        well as teleports. sqrt(400) = 20 world units from anchor.
			static constexpr float kCameraWalkResetThresholdSq = 400.0f;
		};
	}

}

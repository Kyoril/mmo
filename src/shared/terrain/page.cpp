
#include "page.h"

#include "terrain.h"
#include "scene_graph/scene.h"
#include "scene_graph/manual_render_object.h"
#include "scene_graph/scene_node.h"

#include <algorithm>
#include <sstream>

#include "tile.h"
#include "terrain_batch.h"
#include "terrain_raycast.h"
#include "terrain_region_math.h"
#include "assets/asset_registry.h"
#include "graphics/texture_mgr.h"
#include "base/chunk_writer.h"
#include "base/utilities.h"
#include "binary_io/stream_sink.h"
#include "log/default_log_levels.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/mesh_manager.h"
#include "terrain_io/page_chunks.h"
#include "terrain_io/page_io.h"
#include "base/profiler.h"

namespace mmo
{
	namespace terrain
	{
		namespace constants
		{
			using terrain_io::VersionChunk;
			using terrain_io::MaterialChunk;
			using terrain_io::VertexChunk;
			using terrain_io::NormalChunk;
			using terrain_io::LayerChunk;
			using terrain_io::AreaChunk;
			using terrain_io::VertexShadingChunk;
			using terrain_io::InnerVertexChunk;
			using terrain_io::InnerNormalChunk;
			using terrain_io::InnerVertexShadingChunk;
			using terrain_io::HoleChunk;
			using terrain_io::WaterChunk;
			using terrain_io::WaterQuadChunk;
			using terrain_io::WaterFlowChunk;
		}

		namespace
		{
			inline uint32 CalculateARGB(const Vector4 &val)
			{
				return (
					static_cast<uint32>(val.w * 255) << 24 |
					static_cast<uint32>(val.z * 255) << 16 |
					static_cast<uint32>(val.y * 255) << 8 |
					static_cast<uint32>(val.x * 255));
			}

			/// Water UVs run u along +X and v along +Z by default (derived from world position); river
			/// pages carry flow-aligned UVs and a matching frame per vertex. The underside only flips the
			/// normal: it shares the top face's UV parameterisation, so flipping the binormal too would
			/// mirror the ripple slopes.
			/// A tangent frame per triangle corner, so neighbouring quads share it at shared vertices.
			struct VertexFrame
			{
				Vector3 tangent = Vector3::UnitX;
				Vector3 binormal = Vector3::UnitZ;
			};

			void SetCornerBases(ManualTriangleListOperation::Triangle& triangle, const Vector3& normal,
				const VertexFrame& a, const VertexFrame& b, const VertexFrame& c)
			{
				const VertexFrame* frames[3] = { &a, &b, &c };
				for (uint8 i = 0; i < 3; ++i)
				{
					triangle.SetNormal(i, normal);
					triangle.SetTangent(i, frames[i]->tangent);
					triangle.SetBinormal(i, frames[i]->binormal);
				}
			}
		}
		Page::Page(Terrain &terrain, const int32 x, const int32 z)
			: m_terrain(terrain), m_x(x), m_z(z), m_preparing(false), m_prepared(false), m_loaded(false)
		{
			const auto offset = Vector3(
				static_cast<float>(static_cast<double>(m_x - 32) * constants::PageSize),
				0.0f,
				static_cast<float>(static_cast<double>(m_z - 32) * constants::PageSize));

			// Bounding box
			m_boundingBox = AABB(
				offset,
				offset + Vector3(constants::PageSize, 0.0f, constants::PageSize));

			m_pageNode = m_terrain.GetNode()->CreateChildSceneNode();
			m_pageNode->SetPosition(offset);
		}

		Page::~Page()
		{
			Unload();

			// Destroy the water render object before the scene node it is attached to
			if (m_waterRenderObject)
			{
				m_terrain.GetScene().DestroyManualRenderObject(*m_waterRenderObject);
				m_waterRenderObject = nullptr;
			}

			if (m_pageNode != nullptr)
			{
				m_terrain.GetScene().DestroySceneNode(*m_pageNode);
				m_pageNode = nullptr;
			}
		}

		bool Page::Prepare()
		{
			if (!BeginPrepare())
			{
				return true;
			}

			if (!PrepareParse())
			{
				AbortPrepare();
				return false;
			}

			return FinalizePrepare();
		}

		bool Page::BeginPrepare()
		{
			// A fresh load has been requested for this page (preparation always starts from the
			// "page became available" path before the EnsurePageIsLoaded streaming loop starts).
			// Clear any leftover unload cancellation from a previous streaming cycle that was
			// aborted mid-load. Without this, the very first Load() of the new cycle would consume
			// the stale m_unloadRequested flag, return true early and stop the loop, leaving the
			// page prepared but empty (no tiles). The player would then fall through the ground and
			// the page would never finish loading until the next visibility toggle.
			m_unloadRequested = false;

			if (IsPrepared() || IsPreparing())
			{
				return false;
			}

			m_preparing = true;
			return true;
		}

		void Page::AbortPrepare()
		{
			m_preparing = false;
		}

		bool Page::PrepareParse()
		{
			ASSERT(m_preparing);

			m_pendingMaterialNames.clear();
			m_materialChunkParsed = false;
			m_innerHeightmapFromFile = false;
			m_innerColorsFromFile = false;

			const String pageFileName = m_terrain.GetBaseFileName() + "/" + std::to_string(m_x) + "_" + std::to_string(m_z) + ".tile";
			if (!AssetRegistry::HasFile(pageFileName))
			{
				// No page file: open ocean. Nothing is allocated (a blank page used to cost several
				// megabytes, the splat layers alone 4 MB), nothing is marked changed, and nothing is
				// saved. The editor materialises it into real terrain when a brush first touches it.
				ReleaseTerrainArrays();
				m_waterMaterialName.clear();
				m_oceanPlaceholder = true;
				return true;
			}

			m_oceanPlaceholder = false;
			AllocateTerrainArrays();

			{
				std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(pageFileName);
				ASSERT(file);

				// Lets start fresh
				RemoveAllChunkHandlers();

				// Register chunk handler
				AddChunkHandler(*constants::VersionChunk, true, *this, &Page::ReadMCVRChunk);

				io::StreamSource source{*file};
				io::Reader reader{source};
				if (!Read(reader))
				{
					ELOG("Failed to read page file '" << pageFileName << "'!");
					return false;
				}

					// If inner heights were not loaded from file (legacy page without IVCM chunk),
				// derive them from the outer vertex grid so the terrain renders correctly.
				if (!m_innerHeightmapFromFile)
				{
					const uint32 newSide = constants::InnerVerticesPerPageSide;
					for (uint32 j = 0; j < newSide; ++j)
					{
						for (uint32 i = 0; i < newSide; ++i)
						{
							const uint32 ox = i;
							const uint32 oz = j;
							const float h00 = GetHeightAt(ox, oz);
							const float h10 = GetHeightAt(ox + 1, oz);
							const float h01 = GetHeightAt(ox, oz + 1);
							const float h11 = GetHeightAt(ox + 1, oz + 1);
							m_innerHeightmap[i + j * newSide] = (h00 + h10 + h01 + h11) * 0.25f;

							// Approximate inner normals from outer normals
							Vector3 n00 = CalculateNormalAt(ox, oz);
							Vector3 n10 = CalculateNormalAt(ox + 1, oz);
							Vector3 n01 = CalculateNormalAt(ox, oz + 1);
							Vector3 n11 = CalculateNormalAt(ox + 1, oz + 1);
							Vector3 avg = ((n00 + n10 + n01 + n11) * 0.25f).NormalizedCopy();
							m_innerNormals[i + j * newSide] = EncodeNormalSNorm8(avg.x, avg.y, avg.z);
						}
					}

					// Mark as changed so the derived inner data is persisted on the next save
					m_changed = true;
				}

				// Inner vertex colours are derived on their own flag, not the heightmap's. The
				// two chunks are independent and both optional, so a page can carry inner heights
				// while predating the inner-shading chunk. Since the mesh now reads these rather
				// than averaging the corners, leaving them at their 0xffffffff default would
				// render white dots across any page whose outer vertices were painted.
				if (!m_innerColorsFromFile)
				{
					const uint32 newSide = constants::InnerVerticesPerPageSide;
					for (uint32 j = 0; j < newSide; ++j)
					{
						for (uint32 i = 0; i < newSide; ++i)
						{
							const Color c00(GetColorAt(i, j));
							const Color c10(GetColorAt(i + 1, j));
							const Color c01(GetColorAt(i, j + 1));
							const Color c11(GetColorAt(i + 1, j + 1));
							const Color avgColor = (c00 + c10 + c01 + c11) * 0.25f;
							m_innerColors[i + j * newSide] = avgColor.GetARGB();
						}
					}

					// Mark as changed so the derived inner colours are persisted on the next save
					m_changed = true;
				}
			}

			return true;
		}

		void Page::AllocateTerrainArrays()
		{
			constexpr size_t outerVertexCount = static_cast<size_t>(constants::OuterVerticesPerPageSide) * constants::OuterVerticesPerPageSide;
			constexpr size_t innerVertexCount = static_cast<size_t>(constants::InnerVerticesPerPageSide) * constants::InnerVerticesPerPageSide;
			constexpr size_t tileCount = static_cast<size_t>(constants::TilesPerPage) * constants::TilesPerPage;
			const EncodedNormal8 up = EncodeNormalSNorm8(0.0f, 1.0f, 0.0f);

			// Page stores only outer vertices (shared between tiles) plus the inner (cell-centre)
			// vertices for full editor precision.
			m_heightmap.assign(outerVertexCount, 0.0f);
			m_normals.assign(outerVertexCount, up);
			m_materials.assign(tileCount, nullptr);
			m_layers.assign(static_cast<size_t>(constants::PixelsPerPage) * constants::PixelsPerPage, 0x000000FF);
			m_tileZones.assign(tileCount, 0);
			m_colors.assign(outerVertexCount, 0xffffffff);

			// One 64-bit value per tile, all zeros = no holes
			m_holeMap.assign(tileCount, 0);

			// One entry per tile, defaults = no water
			m_waterQuadMasks.assign(tileCount, 0ULL);
			m_waterVertexHeights.assign(outerVertexCount, 0.0f);
			m_waterTypes.assign(tileCount, static_cast<uint8>(WaterType::None));

			m_innerHeightmap.assign(innerVertexCount, 0.0f);
			m_innerNormals.assign(innerVertexCount, up);
			m_innerColors.assign(innerVertexCount, 0xffffffff);
		}

		void Page::ReleaseTerrainArrays()
		{
			// Release the storage, not just the contents: page objects live as long as the world, so
			// clear() kept every page ever streamed in at its full size.
			const auto release = [](auto &container)
			{
				std::remove_reference_t<decltype(container)>().swap(container);
			};
			release(m_heightmap);
			release(m_normals);
			release(m_innerHeightmap);
			release(m_innerNormals);
			release(m_innerColors);
			release(m_materials);
			release(m_layers);
			release(m_tileZones);
			release(m_colors);
			release(m_holeMap);
			release(m_waterQuadMasks);
			release(m_waterVertexHeights);
			release(m_waterTypes);
			release(m_waterFlowUVs);
			release(m_waterFlowSpeeds);
		}

		void Page::NotifyOceanMaskChanged()
		{
			m_terrain.NotifyOceanMaskChanged();
		}

		void Page::MarkChanged()
		{
			m_changed = true;
			m_terrain.NotifyDataChanged();
		}

		bool Page::IsOceanPlaceholder() const
		{
			return m_oceanPlaceholder && IsPrepared();
		}

		bool Page::MaterializeOceanPlaceholder(const float seabedHeight, const float seaLevel)
		{
			if (!IsOceanPlaceholder())
			{
				return false;
			}

			AllocateTerrainArrays();

			std::fill(m_heightmap.begin(), m_heightmap.end(), seabedHeight);
			std::fill(m_innerHeightmap.begin(), m_innerHeightmap.end(), seabedHeight);
			std::fill(m_waterQuadMasks.begin(), m_waterQuadMasks.end(), ~0ULL);
			std::fill(m_waterTypes.begin(), m_waterTypes.end(), static_cast<uint8>(WaterType::Ocean));
			std::fill(m_waterVertexHeights.begin(), m_waterVertexHeights.end(), seaLevel);

			m_oceanPlaceholder = false;
			MarkChanged();
			NotifyOceanMaskChanged();

			// A loaded placeholder has no tiles yet: build them now so the stroke that triggered this
			// shows up at once. Load() creates one tile per call and finishes with the water mesh.
			if (m_loaded)
			{
				m_loaded = false;
				m_unloadRequested = false;
				m_Tiles.clear();
				while (!Load())
				{
				}
			}

			return true;
		}

		bool Page::FinalizePrepare()
		{
			PROFILE_SCOPE("Stream: TerrainPage::FinalizePrepare");
			ASSERT(m_preparing);

			// Resolve the material names collected during parsing. This must happen on the main
			// thread: MaterialManager::Load deserializes materials and creates GPU shader objects.
			// Pages without a material chunk keep the default-initialized material array.
			if (m_materialChunkParsed)
			{
				m_materials.clear();
				m_materials.reserve(m_pendingMaterialNames.size());
				for (const String& materialName : m_pendingMaterialNames)
				{
					if (materialName.empty())
					{
						m_materials.push_back(nullptr);
					}
					else
					{
						// The MaterialManager caches by name, so repeated loads are cheap.
						m_materials.push_back(MaterialManager::Get().Load(materialName));
					}
				}

				m_pendingMaterialNames.clear();
				m_materialChunkParsed = false;
			}

			m_prepared = true;
			m_preparing = false;

			NotifyOceanMaskChanged();

			return true;
		}

		bool Page::IsValid() const
		{
			return ChunkReader::IsValid();
		}

		bool Page::OnReadFinished()
		{
			return ChunkReader::OnReadFinished();
		}

		bool Page::Load()
		{
			PROFILE_SCOPE("Stream: TerrainPage::Load");
			if (m_unloadRequested)
			{
				m_unloadRequested = false;
				return true;
			}

			if (!IsLoadable())
			{
				return m_loaded;
			}

			// An ocean placeholder has nothing to build: no tiles, no water render object (the ocean
			// renderer draws it). It still counts as loaded so streaming moves on.
			if (IsOceanPlaceholder())
			{
				m_loaded = true;
				return true;
			}

			// Build file name
			std::stringstream stream;
			stream << m_terrain.GetBaseFileName() << "_" << std::setfill('0') << std::setw(2) << m_x << "_" << std::setfill('0') << std::setw(2) << m_z;

			// Get filename
			const String filename = stream.str();

			String pageBaseName = "Page_" + std::to_string(m_x) + "_" + std::to_string(m_z);
			if (m_Tiles.empty())
			{
				// The names of the old tiles' textures are needed again
				while (!ContinueUnload())
				{
				}

				m_Tiles = TileGrid(constants::TilesPerPage, constants::TilesPerPage);
				m_loadCursor = 0;
				m_batchCursor = 0;

				// Initialise the page bounding box to the full horizontal page extent so that each
				// tile created below can be combined into it incrementally (instead of recombining the
				// whole grid on every Load step).
				const Vector3 baseOffset = Vector3(
					static_cast<float>(static_cast<double>(m_x - 32) * constants::PageSize),
					0.0f,
					static_cast<float>(static_cast<double>(m_z - 32) * constants::PageSize));
				m_boundingBox = AABB(baseOffset, baseOffset + Vector3(constants::PageSize, 0.0f, constants::PageSize));
			}

			constexpr uint32 tileCount = constants::TilesPerPage * constants::TilesPerPage;

			// Merge the tiles into quarter-page render batches when batch rendering is enabled (client), again one
			// step per call. The tiles stay alive for collision/picking but stop rendering themselves.
			constexpr uint32 quarterCount = 4;
			if (m_loadCursor >= tileCount && m_terrain.IsBatchRenderingEnabled() && m_batchCursor < quarterCount)
			{
				CreateTerrainBatches(m_batchCursor % 2, m_batchCursor / 2);
				++m_batchCursor;
				return false;
			}

			// Create at most one tile per call (spreading the cost across frames), resuming from the
			// cursor so we never rescan already-loaded tiles.
			while (m_loadCursor < tileCount)
			{
				const unsigned int i = m_loadCursor / constants::TilesPerPage;
				const unsigned int j = m_loadCursor % constants::TilesPerPage;
				auto &tile = m_Tiles(i, j);

				// Tile already loaded (e.g. a partially pre-populated grid)? Advance past it.
				if (tile)
				{
					++m_loadCursor;
					continue;
				}

				String tileName = pageBaseName + "_Tile_" + std::to_string(i) + "_" + std::to_string(j);
				tile = std::make_unique<Tile>(tileName, *this, i * (constants::OuterVerticesPerTileSide - 1), j * (constants::OuterVerticesPerTileSide - 1));

				// Setup tile material assignment
				if (const int tileIndex = i + j * constants::TilesPerPage; tileIndex < m_materials.size())
				{
					tile->SetMaterial(m_materials[tileIndex]);
				}

				// Ensure tile respects selection query
				tile->SetQueryFlags(m_terrain.GetTileSceneQueryFlags());

				// With batch rendering the page is drawn by the TerrainBatches created once every tile
				// exists. Drawing the tiles one by one until then only flickers the page in, and fights
				// the distant-terrain stand-in that covers the page until it is complete.
				if (m_terrain.IsBatchRenderingEnabled())
				{
					tile->SetExcludedFromRendering(true);
				}
				m_pageNode->AttachObject(*tile);

				// Grow the page bounding box by the new tile instead of recombining the whole grid.
				m_boundingBox.Combine(tile->GetWorldBoundingBox(true));

				++m_loadCursor;
				break;
			}

			const bool isComplete = m_loadCursor >= tileCount && (!m_terrain.IsBatchRenderingEnabled() || m_batchCursor >= quarterCount);

			if (isComplete)
			{
				m_loaded = true;

				// Create or re-attach the water render object (must be on main thread)
				if (!m_waterRenderObject)
				{
					const String waterName = "Water_" + std::to_string(m_x) + "_" + std::to_string(m_z);
					m_waterRenderObject = m_terrain.GetScene().CreateManualRenderObject(waterName);
					m_waterRenderObject->SetQueryFlags(0);
					m_waterRenderObject->SetCastShadows(false);
				}

				if (m_waterRenderObject && !m_waterRenderObject->GetParentSceneNode())
				{
					m_pageNode->AttachObject(*m_waterRenderObject);
				}

				// Honour the terrain-wide water visibility setting for freshly streamed pages.
				if (m_waterRenderObject)
				{
					m_waterRenderObject->SetVisible(m_terrain.IsWaterVisible());
				}

				RebuildWaterMesh();

				// Canonical bounding-box recompute once the page is fully loaded. During loading the
				// box is grown incrementally per tile (above), so no per-step full recombine is needed.
				UpdateBoundingBox();

				for (const auto& batch : m_batches)
				{
					m_pageNode->AttachObject(*batch);
				}
			}

			return m_loaded;
		}

		void Page::CreateTerrainBatches(const uint32 quadX, const uint32 quadY)
		{
			PROFILE_SCOPE("Stream: CreateTerrainBatches");
			ASSERT(!m_loaded);

			constexpr uint32 tilesPerBatch = TerrainBatch::TilesPerBatchSide;
			constexpr uint32 batchPixels = TerrainBatch::PixelsPerBatchSide;

			const String pageBaseName = "PageBatch_" + std::to_string(m_x) + "_" + std::to_string(m_z);

			// Build the quadrant-wide coverage/splat texture from the page layer data. This
			// replaces the member tiles' individual coverage textures for rendering purposes
			// and mirrors their pixel-window layout (adjacent windows share a border pixel).
			const String quadName = pageBaseName + "_" + std::to_string(quadX) + "_" + std::to_string(quadY);
			ASSERT(quadName + "_Coverage" == GetBatchCoverageTextureName(quadX, quadY));

			std::vector<uint32> buffer(batchPixels * batchPixels);

			const size_t pixelStartX = static_cast<size_t>(quadX) * tilesPerBatch * (constants::PixelsPerTile - 1);
			const size_t pixelStartY = static_cast<size_t>(quadY) * tilesPerBatch * (constants::PixelsPerTile - 1);

			for (size_t x = 0; x < batchPixels; ++x)
			{
				for (size_t y = 0; y < batchPixels; ++y)
				{
					buffer[y + x * batchPixels] = GetLayersAt(pixelStartX + x, pixelStartY + y);
				}
			}

			TexturePtr coverage = TextureManager::Get().CreateManual(quadName + "_Coverage", batchPixels, batchPixels, R8G8B8A8, BufferUsage::StaticWriteOnly);
			ASSERT(coverage);
			coverage->LoadRaw(buffer.data(), batchPixels * batchPixels * 4);
			coverage->SetTextureAddressMode(TextureAddressMode::Clamp);
			coverage->SetFilter(TextureFilter::Anisotropic);

			// Group the quadrant's tiles by base material — one batch (draw call) per group.
			std::vector<std::pair<MaterialPtr, std::vector<Tile*>>> groups;
			for (uint32 ty = 0; ty < tilesPerBatch; ++ty)
			{
				for (uint32 tx = 0; tx < tilesPerBatch; ++tx)
				{
					Tile* tile = GetTile(quadX * tilesPerBatch + tx, quadY * tilesPerBatch + ty);
					ASSERT(tile);

					MaterialPtr baseMaterial = tile->GetBaseMaterial();

					auto groupIt = std::find_if(groups.begin(), groups.end(), [&baseMaterial](const auto& group)
						{
							return group.first == baseMaterial;
						});
					if (groupIt == groups.end())
					{
						groupIt = groups.emplace(groups.end(), baseMaterial, std::vector<Tile*>{});
					}

					groupIt->second.push_back(tile);
				}
			}

			uint32 groupIndex = 0;
			for (auto& [material, tiles] : groups)
			{
				auto batch = std::make_unique<TerrainBatch>(
					quadName + "_" + std::to_string(groupIndex++),
					*this, quadX, quadY, material, coverage, tiles);

				// Batches render only — scene queries (picking, collision) keep going
				// through the individual tiles.
				batch->SetQueryFlags(0);

				for (Tile* tile : tiles)
				{
					tile->SetExcludedFromRendering(true);
				}

				m_batches.push_back(std::move(batch));
			}
		}

		void Page::Unload()
		{
			BeginUnload();
			while (!ContinueUnload())
			{
			}
		}

		void Page::BeginUnload()
		{
			PROFILE_SCOPE("Stream: TerrainPage::Unload");
			if (!m_loaded)
			{
				m_unloadRequested = true;
			}

			for (auto& batch : m_batches)
			{
				batch->DetachFromParent();
				m_retiredBatches.push_back(std::move(batch));
			}
			m_batches.clear();

			for (auto& tile : m_Tiles)
			{
				if (!tile)
				{
					continue;
				}

				tile->DetachFromParent();
				m_retiredTiles.push_back(std::move(tile));
			}

			// Detach water render object so it is invisible while the page is unloaded
			if (m_waterRenderObject)
			{
				m_waterRenderObject->DetachFromParent();
			}

			m_loaded = false;
			m_Tiles.clear();
		}

		bool Page::ContinueUnload()
		{
			PROFILE_SCOPE("Stream: TerrainPage::ContinueUnload");

			// The merged render batches go before the tiles they reference.
			if (!m_retiredBatches.empty())
			{
				m_retiredBatches.clear();

				// Their quadrant coverage textures are named manual textures, which the texture manager
				// would otherwise keep forever (one set per page ever visited).
				for (uint32 quadY = 0; quadY < 2; ++quadY)
				{
					for (uint32 quadX = 0; quadX < 2; ++quadX)
					{
						TextureManager::Get().ReleaseIfUnreferenced(GetBatchCoverageTextureName(quadX, quadY));
					}
				}

				return m_retiredTiles.empty();
			}

			constexpr size_t tilesPerStep = 8;
			m_retiredTiles.resize(m_retiredTiles.size() - std::min(tilesPerStep, m_retiredTiles.size()));
			return m_retiredTiles.empty();
		}

		void Page::Destroy()
		{
			if (IsPreparing())
			{
				return;
			}

			if (IsLoaded())
			{
				Unload();
			}

			while (!ContinueUnload())
			{
			}

			// Destroy the water render object (GPU resource) along with the page data
			if (m_waterRenderObject)
			{
				m_terrain.GetScene().DestroyManualRenderObject(*m_waterRenderObject);
				m_waterRenderObject = nullptr;
			}

			// Unload all loaded data so we will have to reload it again later. Release the storage, not
			// just the contents: page objects live as long as the world, so clear() kept every page ever
			// streamed in at its full size (the splat layers alone are 4 MB per page).
			const bool wasPrepared = IsPrepared();
			ReleaseTerrainArrays();
			String().swap(m_waterMaterialName);

			m_prepared = false;
			m_preparing = false;
			m_oceanPlaceholder = false;

			if (wasPrepared)
			{
				NotifyOceanMaskChanged();
			}
		}

		Tile *Page::GetTile(const uint32 x, const uint32 y)
		{
			if (x >= m_Tiles.width() ||
				y >= m_Tiles.height())
			{
				return nullptr;
			}

			return m_Tiles(x, y).get();
		}

		Tile *Page::GetTileAt(float x, float z)
		{
			// Is the tile inside our bounds?
			if (x <= m_boundingBox.min.x || x >= m_boundingBox.max.x ||
				z <= m_boundingBox.min.z || z >= m_boundingBox.max.z)
			{
				return nullptr;
			}

			x -= m_boundingBox.min.x;
			z -= m_boundingBox.min.z;

			return GetTile(static_cast<uint32>((x / constants::PageSize) * constants::TilesPerPage), static_cast<uint32>((z / constants::PageSize) * constants::TilesPerPage));
		}

		Terrain &Page::GetTerrain()
		{
			return m_terrain;
		}

		uint32 Page::GetX() const
		{
			return m_x;
		}

		uint32 Page::GetY() const
		{
			return m_z;
		}

		uint32 Page::GetID() const
		{
			return m_x + m_z * m_terrain.GetWidth();
		}

		float Page::GetHeightAt(const size_t x, const size_t y) const
		{
			if (!IsPrepared() || m_heightmap.empty())
			{
				return 0.0f;
			}

			if (x >= constants::OuterVerticesPerPageSide ||
				y >= constants::OuterVerticesPerPageSide)
			{
				return 0.0f;
			}

			return m_heightmap[x + y * constants::OuterVerticesPerPageSide];
		}

		uint32 Page::GetColorAt(size_t x, size_t y) const
		{
			if (!IsPrepared() || m_colors.empty())
			{
				return 0xffffffff;
			}

			if (x >= constants::OuterVerticesPerPageSide ||
				y >= constants::OuterVerticesPerPageSide)
			{
				return 0xffffffff;
			}

			return m_colors[x + y * constants::OuterVerticesPerPageSide];
		}

		MaterialPtr Page::GetTileMaterial(const uint32 x, const uint32 y) const
		{
			const size_t index = static_cast<size_t>(x) + static_cast<size_t>(y) * constants::TilesPerPage;
			if (x < constants::TilesPerPage && y < constants::TilesPerPage && index < m_materials.size() && m_materials[index])
			{
				return m_materials[index];
			}

			return m_terrain.GetDefaultMaterial();
		}

		uint32 Page::GetLayersAt(const size_t x, const size_t y) const
		{
			if (!IsPrepared() || m_layers.empty())
			{
				return 0;
			}

			if (x >= constants::PixelsPerPage ||
				y >= constants::PixelsPerPage)
			{
				return 0;
			}

			const size_t index = x + y * constants::PixelsPerPage;
			ASSERT(index < m_layers.size());
			return m_layers[index];
		}

		float Page::GetSmoothHeightAt(float x, float y) const
		{
			// scale down
			const float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));
			x /= scale;
			y /= scale;

			// retrieve height from heightmap via bilinear interpolation
			size_t xi = (size_t)x, zi = (size_t)y;
			float xpct = x - xi, zpct = y - zi;
			if (xi == constants::OuterVerticesPerPageSide - 1)
			{
				// one too far
				--xi;
				xpct = 1.0f;
			}
			if (zi == constants::OuterVerticesPerPageSide - 1)
			{
				--zi;
				zpct = 1.0f;
			}

			// retrieve heights
			float heights[4];
			heights[0] = GetHeightAt(xi, zi);
			heights[1] = GetHeightAt(xi, zi + 1);
			heights[2] = GetHeightAt(xi + 1, zi);
			heights[3] = GetHeightAt(xi + 1, zi + 1);

			// interpolate
			float w[4];
			w[0] = (1.0f - xpct) * (1.0f - zpct);
			w[1] = (1.0f - xpct) * zpct;
			w[2] = xpct * (1.0f - zpct);
			w[3] = xpct * zpct;
			float ipHeight = w[0] * heights[0] + w[1] * heights[1] + w[2] * heights[2] + w[3] * heights[3];

			return ipHeight;
		}

		float Page::GetSurfaceHeightAt(float x, float y) const
		{
			constexpr float cellSize = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));
			constexpr float lastCell = static_cast<float>(constants::InnerVerticesPerPageSide - 1);
			x = std::max(0.0f, x / cellSize);
			y = std::max(0.0f, y / cellSize);
			const size_t cellX = static_cast<size_t>(std::min(x, lastCell));
			const size_t cellZ = static_cast<size_t>(std::min(y, lastCell));

			raycast::CellHeights cell;
			cell.corners[0] = GetHeightAt(cellX, cellZ);
			cell.corners[1] = GetHeightAt(cellX + 1, cellZ);
			cell.corners[2] = GetHeightAt(cellX, cellZ + 1);
			cell.corners[3] = GetHeightAt(cellX + 1, cellZ + 1);
			cell.inner = GetInnerHeightAt(cellX, cellZ);
			return raycast::HeightInCell(cell, std::min(1.0f, x - static_cast<float>(cellX)), std::min(1.0f, y - static_cast<float>(cellZ)));
		}

		Vector3 Page::GetSmoothNormalAt(float x, float y) const
		{
			// scale down
			const float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));
			x /= scale;
			y /= scale;

			// retrieve height from heightmap via bilinear interpolation
			size_t xi = (size_t)x, zi = (size_t)y;
			float xpct = x - xi, zpct = y - zi;
			if (xi == constants::OuterVerticesPerPageSide - 1)
			{
				// one too far
				--xi;
				xpct = 1.0f;
			}
			if (zi == constants::OuterVerticesPerPageSide - 1)
			{
				--zi;
				zpct = 1.0f;
			}

			// retrieve normals
			const Vector3 n00 = GetNormalAt(xi, zi);
			const Vector3 n01 = GetNormalAt(xi, zi + 1);
			const Vector3 n10 = GetNormalAt(xi + 1, zi);
			const Vector3 n11 = GetNormalAt(xi + 1, zi + 1);

			// Bilinear interpolation
			const Vector3 n0 = n00 * (1.0f - xpct) + n10 * xpct;
			const Vector3 n1 = n01 * (1.0f - xpct) + n11 * xpct;

			// Then interpolate the result along the z-axis.
			return (n0 * (1.0f - zpct) + n1 * zpct).NormalizedCopy();
		}

		Vector4 Page::GetSmoothColorAt(float x, float y) const
		{
			if (!IsPrepared())
			{
				return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
			}

			const float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));
			x /= scale;
			y /= scale;

			constexpr float maxCell = static_cast<float>(constants::OuterVerticesPerPageSide - 1);
			x = std::clamp(x, 0.0f, maxCell);
			y = std::clamp(y, 0.0f, maxCell);

			const size_t xi = std::min(static_cast<size_t>(x), static_cast<size_t>(constants::InnerVerticesPerPageSide - 1));
			const size_t zi = std::min(static_cast<size_t>(y), static_cast<size_t>(constants::InnerVerticesPerPageSide - 1));

			const region_math::CellFanWeights w = region_math::ComputeCellFanWeights(x - static_cast<float>(xi), y - static_cast<float>(zi));

			const auto unpack = [](const uint32 argb)
			{
				return Vector4(
					static_cast<float>((argb >> 16) & 0xFF) / 255.0f,
					static_cast<float>((argb >> 8) & 0xFF) / 255.0f,
					static_cast<float>(argb & 0xFF) / 255.0f,
					static_cast<float>((argb >> 24) & 0xFF) / 255.0f);
			};

			return unpack(GetColorAt(xi, zi)) * w.w00
				+ unpack(GetColorAt(xi + 1, zi)) * w.w10
				+ unpack(GetColorAt(xi, zi + 1)) * w.w01
				+ unpack(GetColorAt(xi + 1, zi + 1)) * w.w11
				+ unpack(GetInnerColorAt(xi, zi)) * w.centre;
		}

		void Page::UpdateTiles(const int fromX, const int fromZ, const int toX, const int toZ, const bool normalsOnly)
		{
			if (!m_loaded)
			{
				return;
			}

			unsigned int fromTileX = fromX / (constants::OuterVerticesPerTileSide - 1);
			unsigned int fromTileZ = fromZ / (constants::OuterVerticesPerTileSide - 1);
			unsigned int toTileX = toX / (constants::OuterVerticesPerTileSide - 1);
			unsigned int toTileZ = toZ / (constants::OuterVerticesPerTileSide - 1);

			if (fromTileX >= constants::TilesPerPage || fromTileZ >= constants::TilesPerPage)
			{
				return;
			}

			if (toTileX >= constants::TilesPerPage)
			{
				toTileX = constants::TilesPerPage - 1;
			}
			if (toTileZ >= constants::TilesPerPage)
			{
				toTileZ = constants::TilesPerPage - 1;
			}

			for (unsigned int x = fromTileX; x <= toTileX; x++)
			{
				for (unsigned int z = fromTileZ; z <= toTileZ; z++)
				{
					Tile *pTile = GetTile(x, z);
					if (pTile != nullptr)
					{
						if (normalsOnly)
						{
							// pTile->UpdateVertexNormals();
						}
						else
						{
							pTile->UpdateTerrain(fromX, fromZ, toX, toZ);
						}
					}
				}
			}

			if (!normalsOnly)
			{
				// A merged batch renders a snapshot of its member tiles taken when it was built, so
				// the batches covering the touched tiles have to re-take theirs. At most four exist
				// per page and only the overlapping ones are rebuilt, so a brush stroke confined to
				// one quadrant does not pay for the other three.
				for (const auto& batch : m_batches)
				{
					const unsigned int quadMinTileX = batch->GetQuadX() * TerrainBatch::TilesPerBatchSide;
					const unsigned int quadMinTileZ = batch->GetQuadY() * TerrainBatch::TilesPerBatchSide;
					const unsigned int quadMaxTileX = quadMinTileX + TerrainBatch::TilesPerBatchSide - 1;
					const unsigned int quadMaxTileZ = quadMinTileZ + TerrainBatch::TilesPerBatchSide - 1;

					if (fromTileX <= quadMaxTileX && toTileX >= quadMinTileX &&
						fromTileZ <= quadMaxTileZ && toTileZ >= quadMinTileZ)
					{
						batch->NotifyTilesChanged();
					}
				}

				UpdateBoundingBox();

				// The water mesh bakes the water depth over the terrain into its vertex colours for
				// the shore foam, so reshaping the ground under water has to rebuild it too.
				RebuildWaterMesh();
			}
		}

		void Page::UpdateTileCoverage(const int fromX, const int fromZ, const int toX, const int toZ)

		{
			if (!m_loaded)
			{
				return;
			}

			unsigned int fromTileX = fromX / (constants::PixelsPerTile - 1);
			unsigned int fromTileZ = fromZ / (constants::PixelsPerTile - 1);
			unsigned int toTileX = toX / (constants::PixelsPerTile - 1);
			unsigned int toTileZ = toZ / (constants::PixelsPerTile - 1);

			if (fromTileX >= constants::TilesPerPage || fromTileZ >= constants::TilesPerPage)
			{
				return;
			}

			if (toTileX >= constants::TilesPerPage)
				toTileX = constants::TilesPerPage - 1;
			if (toTileZ >= constants::TilesPerPage)
				toTileZ = constants::TilesPerPage - 1;

			for (unsigned int x = fromTileX; x <= toTileX; x++)
			{
				for (unsigned int z = fromTileZ; z <= toTileZ; z++)
				{
					Tile *pTile = GetTile(x, z);
					if (pTile != nullptr)
					{
						pTile->UpdateCoverageMap();
					}
				}
			}
		}

		Vector3 Page::GetNormalAt(const uint32 x, const uint32 z) const
		{
			ASSERT(x < constants::OuterVerticesPerPageSide && z < constants::OuterVerticesPerPageSide);
			if (m_normals.empty() || x >= constants::OuterVerticesPerPageSide || z >= constants::OuterVerticesPerPageSide)
			{
				// No terrain (unprepared page or ocean placeholder): flat.
				return Vector3::UnitY;
			}

			Vector3 normal;
			DecodeNormalSNorm8(m_normals[x + z * constants::OuterVerticesPerPageSide], normal.x, normal.y, normal.z);
			return normal;
		}

		float Page::GetInnerHeightAt(size_t x, size_t y) const
		{
			ASSERT(x < constants::InnerVerticesPerPageSide && y < constants::InnerVerticesPerPageSide);
			if (m_innerHeightmap.empty() || x >= constants::InnerVerticesPerPageSide || y >= constants::InnerVerticesPerPageSide)
			{
				return 0.0f;
			}

			return m_innerHeightmap[x + y * constants::InnerVerticesPerPageSide];
		}

		void Page::SetInnerHeightAt(size_t x, size_t y, float value)
		{
			ASSERT(x < constants::InnerVerticesPerPageSide && y < constants::InnerVerticesPerPageSide);
			if (m_innerHeightmap.empty() || x >= constants::InnerVerticesPerPageSide || y >= constants::InnerVerticesPerPageSide)
			{
				return;
			}

			m_innerHeightmap[x + y * constants::InnerVerticesPerPageSide] = value;

			// Recalculate inner normal by averaging surrounding outer normals
			// Inner vertex (x,y) corresponds to the center of outer quad (x,y) to (x+1,y+1)
			const Vector3 n00 = GetNormalAt(x, y);
			const Vector3 n10 = GetNormalAt(x + 1, y);
			const Vector3 n01 = GetNormalAt(x, y + 1);
			const Vector3 n11 = GetNormalAt(x + 1, y + 1);
			const Vector3 avgNormal = ((n00 + n10 + n01 + n11) * 0.25f).NormalizedCopy();
			SetInnerNormalAt(x, y, avgNormal);

			MarkChanged();
		}

		uint32 Page::GetInnerColorAt(size_t x, size_t y) const
		{
			ASSERT(x < constants::InnerVerticesPerPageSide && y < constants::InnerVerticesPerPageSide);
			if (m_innerColors.empty() || x >= constants::InnerVerticesPerPageSide || y >= constants::InnerVerticesPerPageSide)
			{
				return 0xffffffff;
			}

			return m_innerColors[x + y * constants::InnerVerticesPerPageSide];
		}

		void Page::SetInnerColorAt(size_t x, size_t y, uint32 color)
		{
			ASSERT(x < constants::InnerVerticesPerPageSide && y < constants::InnerVerticesPerPageSide);
			if (m_innerColors.empty() || x >= constants::InnerVerticesPerPageSide || y >= constants::InnerVerticesPerPageSide)
			{
				return;
			}

			m_innerColors[x + y * constants::InnerVerticesPerPageSide] = color;
			MarkChanged();
		}

		Vector3 Page::GetInnerNormalAt(size_t x, size_t y) const
		{
			ASSERT(x < constants::InnerVerticesPerPageSide && y < constants::InnerVerticesPerPageSide);
			if (m_innerNormals.empty() || x >= constants::InnerVerticesPerPageSide || y >= constants::InnerVerticesPerPageSide)
			{
				return Vector3::UnitY;
			}

			Vector3 normal;
			DecodeNormalSNorm8(m_innerNormals[x + y * constants::InnerVerticesPerPageSide], normal.x, normal.y, normal.z);
			return normal;
		}

		void Page::SetInnerNormalAt(size_t x, size_t y, const Vector3 &normal)
		{
			ASSERT(x < constants::InnerVerticesPerPageSide && y < constants::InnerVerticesPerPageSide);
			if (m_innerNormals.empty() || x >= constants::InnerVerticesPerPageSide || y >= constants::InnerVerticesPerPageSide)
			{
				return;
			}

			m_innerNormals[x + y * constants::InnerVerticesPerPageSide] = EncodeNormalSNorm8(normal.x, normal.y, normal.z);
			MarkChanged();
		}

		Vector3 Page::CalculateNormalAt(const uint32 x, const uint32 z)
		{
			const float scaling = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide));

			size_t offsX = m_x * (constants::OuterVerticesPerPageSide - 1);
			size_t offsY = m_z * (constants::OuterVerticesPerPageSide - 1);

			const size_t maxX = m_terrain.GetWidth() * (constants::OuterVerticesPerPageSide - 1);
			const size_t maxZ = m_terrain.GetHeight() * (constants::OuterVerticesPerPageSide - 1);

			// Get heights at current position and neighbors
			const float heightCenter = m_terrain.GetAt(offsX + x, offsY + z);

			// Sample all 8 neighbors for smooth normal calculation
			// Handle boundary conditions by clamping to valid range
			const float heightLeft = (x > 0) ? m_terrain.GetAt(offsX + x - 1, offsY + z) : heightCenter;
			const float heightRight = (x < maxX) ? m_terrain.GetAt(offsX + x + 1, offsY + z) : heightCenter;
			const float heightUp = (z > 0) ? m_terrain.GetAt(offsX + x, offsY + z - 1) : heightCenter;
			const float heightDown = (z < maxZ) ? m_terrain.GetAt(offsX + x, offsY + z + 1) : heightCenter;

			// Calculate normal using central differences (smoother than single triangle)
			// This averages the gradients from both sides
			const float dx = (heightRight - heightLeft) / (2.0f * scaling);
			const float dz = (heightDown - heightUp) / (2.0f * scaling);

			// Normal is perpendicular to the tangent plane
			// Cross product of tangent vectors gives the normal
			Vector3 norm(-dx, 1.0f, -dz);
			norm.Normalize();

			if (m_normals.empty() || x >= constants::OuterVerticesPerPageSide || z >= constants::OuterVerticesPerPageSide)
			{
				return norm;
			}

			m_normals[x + z * constants::OuterVerticesPerPageSide] = EncodeNormalSNorm8(norm.x, norm.y, norm.z);
			return norm;
		}

		Vector3 Page::GetTangentAt(const uint32 x, const uint32 z)
		{
			return CalculateTangentAt(x, z);
		}

		Vector3 Page::CalculateTangentAt(const uint32 x, const uint32 z)
		{
			size_t offsX = m_x * (constants::OuterVerticesPerPageSide - 1);
			size_t offsY = m_z * (constants::OuterVerticesPerPageSide - 1);

			int flip = 1;
			Vector3 here = m_terrain.GetVectorAt(x + offsX, z + offsY);
			Vector3 left = m_terrain.GetVectorAt(x + offsX - 1, z + offsY);
			if (left.x < 0.0f)
			{
				flip *= -1;
				left = m_terrain.GetVectorAt(x + offsX + 1, z + offsY);
			}

			left -= here;

			return (left * flip).NormalizedCopy();
		}

		bool Page::IsPrepared() const
		{
			return m_prepared;
		}

		bool Page::IsPreparing() const
		{
			return m_preparing;
		}

		bool Page::IsLoaded() const
		{
			return IsPrepared() && m_loaded;
		}

		bool Page::IsLoadable() const
		{
			return IsPrepared() && !IsLoaded();
		}

		const AABB &Page::GetBoundingBox() const
		{
			return m_boundingBox;
		}

		void Page::UpdateTileSelectionQuery()
		{
			for (const auto &tile : m_Tiles)
			{
				if (tile)
				{
					tile->SetQueryFlags(m_terrain.GetTileSceneQueryFlags());
				}
			}
		}

		bool Page::Save()
		{
			if (m_heightmap.empty())
			{
				// An ocean placeholder (or an unprepared page) has no terrain to write. Writing one
				// would turn open ocean into a blank page file at height 0.
				if (!IsOceanPlaceholder())
				{
					WLOG("Not saving terrain page " << m_x << "x" << m_z << ": it holds no terrain data");
				}

				m_changed = false;
				return true;
			}

			auto file = AssetRegistry::CreateNewFile(GetPageFilename());
			if (!file)
			{
				ELOG("Failed to save changed tile " << m_x << "x" << m_z << ": Failed to create file!");
				return false;
			}

			io::StreamSink sink(*file);
			io::Writer writer(sink);

			// Serialization works on plain data, so resolve material references to their
			// asset names and widen the zone ids to their on-disk type first.
			std::vector<String> materialNames;
			materialNames.reserve(m_materials.size());
			for (const auto &material : m_materials)
			{
				materialNames.push_back(material ? String(material->GetName()) : String());
			}

			std::vector<uint32> zones(m_tileZones.begin(), m_tileZones.end());

			terrain_io::PageDataView view;
			view.heightmap = m_heightmap.data();
			view.innerHeightmap = m_innerHeightmap.data();
			view.normals = m_normals.data();
			view.innerNormals = m_innerNormals.data();
			view.materialNames = materialNames.data();
			view.materialCount = materialNames.size();
			view.layers = m_layers.data();
			view.colors = m_colors.data();
			view.innerColors = m_innerColors.data();
			view.holes = m_holeMap.data();
			view.zones = zones.data();
			view.waterQuadMasks = m_waterQuadMasks.data();
			view.waterTypes = m_waterTypes.data();
			view.waterVertexHeights = m_waterVertexHeights.data();
			view.waterMaterialName = &m_waterMaterialName;
			if (m_waterFlowUVs.size() == static_cast<size_t>(constants::OuterVerticesPerPageSide * constants::OuterVerticesPerPageSide) * 2 &&
				m_waterFlowSpeeds.size() == static_cast<size_t>(constants::OuterVerticesPerPageSide * constants::OuterVerticesPerPageSide))
			{
				view.waterFlowUVs = m_waterFlowUVs.data();
				view.waterFlowSpeeds = m_waterFlowSpeeds.data();
			}

			if (!terrain_io::SavePage(writer, view))
			{
				ELOG("Failed to save changed tile " << m_x << "x" << m_z << "!");
				return false;
			}

			sink.Flush();
			file.reset();

			m_changed = false;
			return true;
		}

		bool Page::ReadMCMTChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			// Read number of materials used
			uint16 numMaterials;
			if (!(reader >> io::read<uint16>(numMaterials)))
			{
				ELOG("Failed to read number of materials used in tile!");
				return false;
			}

			// Only collect the material names here: this chunk may be parsed on a background
			// streaming thread, and the MaterialManager is not thread-safe (material loading
			// creates GPU shader objects). Names are resolved in FinalizePrepare on the main thread.
			m_pendingMaterialNames.clear();
			m_pendingMaterialNames.reserve(numMaterials);

			for (uint16 i = 0; i < numMaterials; ++i)
			{
				String materialName;
				if (!(reader >> io::read_container<uint16>(materialName)))
				{
					ELOG("Failed to read material name from tile " << m_x << "x" << m_z << "!");
					return false;
				}

				m_pendingMaterialNames.push_back(std::move(materialName));
			}

			m_materialChunkParsed = true;

			return reader;
		}

		bool Page::ReadMCVTChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			// Read heightmap data
			if (!(reader >> io::read_range(m_heightmap)))
			{
				ELOG("Failed to read heightmap from tile " << m_x << "x" << m_z << "!");
				return false;
			}

			return reader;
		}

		bool Page::ReadMCIVChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			const bool ok = reader >> io::read_range(m_innerHeightmap);
			if (ok) m_innerHeightmapFromFile = true;
			return ok;
		}

		bool Page::ReadMCINChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			for (auto &normal : m_innerNormals)
			{
				reader.readPOD(normal);
				if (!reader)
				{
					ELOG("Failed to read inner normal from tile " << m_x << "x" << m_z << "!");
					return false;
				}
			}
			return true;
		}

		bool Page::ReadMCISChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			const bool ok = reader >> io::read_range(m_innerColors);
			if (ok) m_innerColorsFromFile = true;
			return ok;
		}

		bool Page::ReadMCHLChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			// Read hole data: only non-zero hole maps are stored
			// Format: uint16 count, then for each: uint16 tileIndex, uint64 holeMap
			uint16 holeCount;
			if (!(reader >> io::read<uint16>(holeCount)))
			{
				ELOG("Failed to read hole count from tile " << m_x << "x" << m_z << "!");
				return false;
			}

			// Clear existing hole data
			m_holeMap.clear();
			m_holeMap.resize(constants::TilesPerPage * constants::TilesPerPage, 0);

			// Read each tile's hole map
			for (uint16 i = 0; i < holeCount; ++i)
			{
				uint16 tileIndex;
				uint64 holeMap;

				if (!(reader >> io::read<uint16>(tileIndex)))
				{
					ELOG("Failed to read hole tile index from tile " << m_x << "x" << m_z << "!");
					return false;
				}

				if (!(reader >> io::read<uint64>(holeMap)))
				{
					ELOG("Failed to read hole map from tile " << m_x << "x" << m_z << "!");
					return false;
				}

				if (tileIndex < m_holeMap.size())
				{
					m_holeMap[tileIndex] = holeMap;
				}
			}

			return true;
		}

		// Legacy v1 chunk readers and resampling helpers
		namespace
		{
			constexpr uint32 kOldVerticesPerTileSide = 18;
			constexpr uint32 kOldVerticesPerPageSide = (kOldVerticesPerTileSide - 1) * terrain::constants::TilesPerPage + 1; // 273

			inline uint32 MapLegacyIndex(uint32 newIdx, uint32 newMax, uint32 oldMax)
			{
				if (newMax == 0)
				{
					return 0;
				}
				const double t = static_cast<double>(newIdx) / static_cast<double>(newMax);
				const double mapped = t * static_cast<double>(oldMax) + 0.5;
				const uint32 idx = static_cast<uint32>(mapped);
				return idx > oldMax ? oldMax : idx;
			}
		}

		bool Page::ReadMCVTChunkV1(io::Reader &reader, uint32 header, uint32 size)
		{
			std::vector<float> legacy;
			legacy.resize(kOldVerticesPerPageSide * kOldVerticesPerPageSide);
			if (!(reader >> io::read_range(legacy)))
			{
				ELOG("Failed to read legacy heightmap from tile " << m_x << "x" << m_z << "!");
				return false;
			}

			const uint32 newSide = constants::OuterVerticesPerPageSide;
			for (uint32 y = 0; y < newSide; ++y)
			{
				const uint32 oy = MapLegacyIndex(y, newSide - 1, kOldVerticesPerPageSide - 1);
				for (uint32 x = 0; x < newSide; ++x)
				{
					const uint32 ox = MapLegacyIndex(x, newSide - 1, kOldVerticesPerPageSide - 1);
					m_heightmap[x + y * newSide] = legacy[ox + oy * kOldVerticesPerPageSide];
				}
			}
			return true;
		}

		bool Page::ReadMCNMChunkV1(io::Reader &reader, uint32 header, uint32 size)
		{
			std::vector<EncodedNormal8> legacy;
			legacy.resize(kOldVerticesPerPageSide * kOldVerticesPerPageSide);
			for (auto &n : legacy)
			{
				reader.readPOD(n);
				if (!reader)
				{
					ELOG("Failed to read legacy normal from tile " << m_x << "x" << m_z << "!");
					return false;
				}
			}

			const uint32 newSide = constants::OuterVerticesPerPageSide;
			for (uint32 y = 0; y < newSide; ++y)
			{
				const uint32 oy = MapLegacyIndex(y, newSide - 1, kOldVerticesPerPageSide - 1);
				for (uint32 x = 0; x < newSide; ++x)
				{
					const uint32 ox = MapLegacyIndex(x, newSide - 1, kOldVerticesPerPageSide - 1);
					m_normals[x + y * newSide] = legacy[ox + oy * kOldVerticesPerPageSide];
				}
			}
			return true;
		}

		bool Page::ReadMCVSChunkV1(io::Reader &reader, uint32 header, uint32 size)
		{
			std::vector<uint32> legacy;
			legacy.resize(kOldVerticesPerPageSide * kOldVerticesPerPageSide);
			if (!(reader >> io::read_range(legacy)))
			{
				return false;
			}

			const uint32 newSide = constants::OuterVerticesPerPageSide;
			for (uint32 y = 0; y < newSide; ++y)
			{
				const uint32 oy = MapLegacyIndex(y, newSide - 1, kOldVerticesPerPageSide - 1);
				for (uint32 x = 0; x < newSide; ++x)
				{
					const uint32 ox = MapLegacyIndex(x, newSide - 1, kOldVerticesPerPageSide - 1);
					m_colors[x + y * newSide] = legacy[ox + oy * kOldVerticesPerPageSide];
				}
			}
			return true;
		}

		bool Page::ReadMCNMChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			// Read heightmap data
			for (auto &normal : m_normals)
			{
				reader.readPOD(normal);

				if (!reader)
				{
					ELOG("Failed to read normal from tile " << m_x << "x" << m_z << "!");
					return false;
				}
			}

			return reader;
		}

		bool Page::ReadMCLYChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			// Read heightmap data
			reader >> io::read_range(m_layers);
			return reader;
		}

		String Page::GetBatchCoverageTextureName(const uint32 quadX, const uint32 quadY) const
		{
			return "PageBatch_" + std::to_string(m_x) + "_" + std::to_string(m_z) + "_" + std::to_string(quadX) + "_" + std::to_string(quadY) + "_Coverage";
		}

		String Page::GetPageFilename() const
		{
			return m_terrain.GetPageFilename(m_x, m_z);
		}

		void Page::BuildLod(terrain_io::PageLodData &out) const
		{
			ASSERT(IsPrepared());

			if (m_heightmap.empty() || m_normals.empty())
			{
				// Ocean placeholder: there is no terrain to derive a LOD from. Callers skip placeholders;
				// this only keeps a stray call from crashing.
				out.Reset();
				return;
			}

			terrain_io::PageLodSource source;
			source.heightmap = m_heightmap.data();
			source.normals = m_normals.data();
			source.waterQuadMasks = m_waterQuadMasks.empty() ? nullptr : m_waterQuadMasks.data();
			source.waterVertexHeights = m_waterVertexHeights.empty() ? nullptr : m_waterVertexHeights.data();
			source.waterTypes = m_waterTypes.size() == m_waterQuadMasks.size() && !m_waterTypes.empty() ? m_waterTypes.data() : nullptr;
			source.seaLevel = m_terrain.GetSeaLevel();
			terrain_io::BuildPageLod(source, out);
		}

		void Page::NotifyTileMaterialChanged(const uint32 x, const uint32 y)
		{
			if (x >= constants::TilesPerPage || y >= constants::TilesPerPage)
			{
				return;
			}

			if (!m_loaded)
			{
				return;
			}

			const uint32 tileIndex = x + y * constants::TilesPerPage;
			Tile* tile = GetTile(x, y);
			if (tile == nullptr || tileIndex >= m_materials.size())
			{
				// An ocean placeholder has no tiles and no material table.
				return;
			}

			MaterialPtr material = tile->GetBaseMaterial();
			if (material == m_terrain.GetDefaultMaterial())
			{
				// Default terrain material does not need to be set explicitly!
				m_materials[tileIndex] = nullptr;
			}
			else
			{
				m_materials[tileIndex] = material;
			}

			MarkChanged();
		}

		void Page::SetHeightAt(const unsigned int x, const unsigned int z, const float value)
		{
			if (m_heightmap.empty() || x >= constants::OuterVerticesPerPageSide || z >= constants::OuterVerticesPerPageSide)
			{
				return;
			}

			m_heightmap[x + z * constants::OuterVerticesPerPageSide] = value;
			NotifyOceanMaskChanged();
			MarkChanged();

			// Recalculate normal at this vertex since height changed
			CalculateNormalAt(x, z);

			// Also recalculate normals for neighboring vertices as they depend on this vertex's height
			// This ensures smooth normal transitions across terrain
			if (x > 0)
			{
				CalculateNormalAt(x - 1, z);
			}
			if (x < constants::OuterVerticesPerPageSide - 1)
			{
				CalculateNormalAt(x + 1, z);
			}
			if (z > 0)
			{
				CalculateNormalAt(x, z - 1);
			}
			if (z < constants::OuterVerticesPerPageSide - 1)
			{
				CalculateNormalAt(x, z + 1);
			}
		}

		void Page::SetColorAt(size_t x, size_t y, uint32 color)
		{
			if (m_colors.empty() || x >= constants::OuterVerticesPerPageSide || y >= constants::OuterVerticesPerPageSide)
			{
				return;
			}

			m_colors[x + y * constants::OuterVerticesPerPageSide] = color;
			MarkChanged();
		}

		void Page::SetLayerAt(const unsigned int x, const unsigned int z, const uint8 layer, const float value)
		{
			if (m_layers.empty() || x >= constants::PixelsPerPage || z >= constants::PixelsPerPage)
			{
				return;
			}

			uint32 &layers = m_layers[x + z * constants::PixelsPerPage];

			Vector4 v;
			v.x = ((layers >> 0) & 0xFF) / 255.0f;
			v.y = ((layers >> 8) & 0xFF) / 255.0f;
			v.z = ((layers >> 16) & 0xFF) / 255.0f;
			v.w = ((layers >> 24) & 0xFF) / 255.0f;

			// Record the old sum (for informational purposes, or checks).
			float oldSum = v.x + v.y + v.z + v.w;

			// Set the chosen channel to newValue
			switch (layer)
			{
			case 0:
				v.x = value;
				break;
			case 1:
				v.y = value;
				break;
			case 2:
				v.z = value;
				break;
			case 3:
				v.w = value;
				break;
			default:
				// Handle error, unknown channel
				return;
			}

			// Compute the sum of all four *after* setting the chosen channel
			const float sumAfter = v.x + v.y + v.z + v.w;

			// If the sum is 0 (or extremely close to 0), we can�t scale.
			// Handle that case gracefully.
			if (std::fabs(sumAfter) < 1e-6f)
			{
				// e.g. just set everything else to 0, or choose a fallback strategy.
				// We'll do a simple fallback here:
				v.x = (layer == 0) ? value : 0.f;
				v.y = (layer == 1) ? value : 0.f;
				v.z = (layer == 2) ? value : 0.f;
				v.w = (layer == 3) ? value : 0.f;

				layers = CalculateARGB(v);
				return;
			}

			// We want the total to be exactly 1. So we figure out the scale factor:
			const float scale = 1.0f / sumAfter;

			// Multiply the entire vector by this scale to force sum == 1
			v.x *= scale;
			v.y *= scale;
			v.z *= scale;
			v.w *= scale;
			layers = CalculateARGB(v);

			MarkChanged();
		}

		void Page::SetLayersAt(const unsigned int x, const unsigned int z, const uint32 packed)
		{
			if (m_layers.empty() || x >= constants::PixelsPerPage || z >= constants::PixelsPerPage)
			{
				return;
			}

			m_layers[x + z * constants::PixelsPerPage] = packed;
			MarkChanged();
		}

		uint32 Page::GetArea(uint32 localTileX, uint32 localTileY) const
		{
			if (m_tileZones.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return 0;
			}

			return m_tileZones[localTileX + localTileY * constants::TilesPerPage];
		}

		void Page::SetArea(uint32 localTileX, uint32 localTileY, uint32 area)
		{
			if (m_tileZones.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return;
			}

			if (GetArea(localTileX, localTileY) == area)
			{
				return;
			}

			m_tileZones[localTileX + localTileY * constants::TilesPerPage] = area;
			MarkChanged();
		}

		bool Page::IsHole(uint32 localTileX, uint32 localTileY, uint32 innerX, uint32 innerY) const
		{
			if (m_holeMap.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage ||
				innerX >= constants::InnerVerticesPerTileSide || innerY >= constants::InnerVerticesPerTileSide)
			{
				return false;
			}

			const uint32 tileIndex = localTileX + localTileY * constants::TilesPerPage;
			const uint32 bitIndex = innerX + innerY * constants::InnerVerticesPerTileSide;
			const uint64 holeMask = m_holeMap[tileIndex];

			return (holeMask & (1ULL << bitIndex)) != 0;
		}

		void Page::SetHole(uint32 localTileX, uint32 localTileY, uint32 innerX, uint32 innerY, bool isHole)
		{
			if (m_holeMap.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage ||
				innerX >= constants::InnerVerticesPerTileSide || innerY >= constants::InnerVerticesPerTileSide)
			{
				return;
			}

			const uint32 tileIndex = localTileX + localTileY * constants::TilesPerPage;
			const uint32 bitIndex = innerX + innerY * constants::InnerVerticesPerTileSide;
			const uint64 bitMask = 1ULL << bitIndex;

			if (isHole)
			{
				m_holeMap[tileIndex] |= bitMask;
			}
			else
			{
				m_holeMap[tileIndex] &= ~bitMask;
			}

			MarkChanged();

			// Update the tile's index buffer to reflect the hole change
			if (Tile *tile = GetTile(localTileX, localTileY))
			{
				tile->UpdateTerrain(0, 0, constants::OuterVerticesPerTileSide - 1, constants::OuterVerticesPerTileSide - 1);
			}
		}

		uint64 Page::GetTileHoleMap(uint32 localTileX, uint32 localTileY) const
		{
			if (m_holeMap.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return 0;
			}

			return m_holeMap[localTileX + localTileY * constants::TilesPerPage];
		}

		uint64 Page::GetWaterQuadMask(uint32 localTileX, uint32 localTileY) const
		{
			if (m_waterQuadMasks.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return 0;
			}
			return m_waterQuadMasks[localTileX + localTileY * constants::TilesPerPage];
		}

		void Page::SetWaterQuadMask(uint32 localTileX, uint32 localTileY, uint64 mask)
		{
			if (m_waterQuadMasks.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return;
			}
			m_waterQuadMasks[localTileX + localTileY * constants::TilesPerPage] = mask;
			MarkChanged();
			NotifyOceanMaskChanged();
		}

		void Page::SetWaterQuadBit(uint32 localTileX, uint32 localTileY, uint32 qx, uint32 qz, bool hasWater)
		{
			if (m_waterQuadMasks.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage ||
				qx >= 8 || qz >= 8)
			{
				return;
			}

			const uint32 tileIdx = localTileX + localTileY * constants::TilesPerPage;
			const uint64 bit = 1ULL << (qx + qz * 8);

			if (hasWater)
			{
				m_waterQuadMasks[tileIdx] |= bit;
			}
			else
			{
				m_waterQuadMasks[tileIdx] &= ~bit;
			}

			MarkChanged();
			NotifyOceanMaskChanged();
		}

		float Page::GetWaterVertexHeight(uint32 pageVertX, uint32 pageVertZ) const
		{
			if (m_waterVertexHeights.empty() || pageVertX >= constants::OuterVerticesPerPageSide || pageVertZ >= constants::OuterVerticesPerPageSide)
			{
				return 0.0f;
			}
			return m_waterVertexHeights[pageVertX + pageVertZ * constants::OuterVerticesPerPageSide];
		}

		void Page::SetWaterVertexHeight(uint32 pageVertX, uint32 pageVertZ, float height)
		{
			if (m_waterVertexHeights.empty() || pageVertX >= constants::OuterVerticesPerPageSide || pageVertZ >= constants::OuterVerticesPerPageSide)
			{
				return;
			}
			m_waterVertexHeights[pageVertX + pageVertZ * constants::OuterVerticesPerPageSide] = height;
			MarkChanged();
		}

		WaterType Page::GetWaterType(uint32 localTileX, uint32 localTileY) const
		{
			if (m_waterTypes.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return WaterType::None;
			}
			return static_cast<WaterType>(m_waterTypes[localTileX + localTileY * constants::TilesPerPage]);
		}

		void Page::SetWaterType(uint32 localTileX, uint32 localTileY, WaterType type)
		{
			if (m_waterTypes.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return;
			}
			m_waterTypes[localTileX + localTileY * constants::TilesPerPage] = static_cast<uint8>(type);
			MarkChanged();
			NotifyOceanMaskChanged();
		}

		bool Page::HasWater(uint32 localTileX, uint32 localTileY) const
		{
			return GetWaterQuadMask(localTileX, localTileY) != 0;
		}

		void Page::ClearWater(uint32 localTileX, uint32 localTileY)
		{
			if (m_waterQuadMasks.empty() || m_waterTypes.empty() || localTileX >= constants::TilesPerPage || localTileY >= constants::TilesPerPage)
			{
				return;
			}
			const uint32 idx = localTileX + localTileY * constants::TilesPerPage;
			m_waterQuadMasks[idx] = 0;
			m_waterTypes[idx] = static_cast<uint8>(WaterType::None);
			MarkChanged();
			NotifyOceanMaskChanged();
		}

		std::function<String(WaterType)> Page::ms_waterMaterialResolver;

		void Page::SetWaterMaterialResolver(std::function<String(WaterType)> resolver)
		{
			ms_waterMaterialResolver = std::move(resolver);
		}

		String Page::ResolveWaterMaterial(const WaterType type)
		{
			if (!ms_waterMaterialResolver)
			{
				return String();
			}

			return ms_waterMaterialResolver(type);
		}

		void Page::SetWaterMaterialName(const String& name)
		{
			if (IsOceanPlaceholder())
			{
				// Nothing to save it into: the placeholder has no page file and draws no water mesh.
				return;
			}

			m_waterMaterialName = name;
			MarkChanged();
		}

		void Page::SetWaterFlow(std::vector<float> uvs, std::vector<uint8> speeds)
		{
			if (IsOceanPlaceholder())
			{
				return;
			}

			constexpr size_t vertexCount = static_cast<size_t>(constants::OuterVerticesPerPageSide) * constants::OuterVerticesPerPageSide;
			if (uvs.size() != vertexCount * 2 || speeds.size() != vertexCount)
			{
				ELOG("Ignoring water flow of the wrong size for terrain page " << m_x << "x" << m_z);
				return;
			}

			m_waterFlowUVs = std::move(uvs);
			m_waterFlowSpeeds = std::move(speeds);
			MarkChanged();
		}

		void Page::ClearWaterFlow()
		{
			if (m_waterFlowUVs.empty() && m_waterFlowSpeeds.empty())
			{
				return;
			}

			m_waterFlowUVs.clear();
			m_waterFlowSpeeds.clear();
			MarkChanged();
		}

		bool Page::GetWaterFlow(const uint32 pageVertX, const uint32 pageVertZ, float& u, float& v, float& speed) const
		{
			constexpr uint32 side = constants::OuterVerticesPerPageSide;
			if (!HasWaterFlow() || pageVertX >= side || pageVertZ >= side || m_waterFlowSpeeds.size() != static_cast<size_t>(side) * side)
			{
				return false;
			}

			const size_t index = static_cast<size_t>(pageVertX) + static_cast<size_t>(pageVertZ) * side;
			u = m_waterFlowUVs[index * 2];
			v = m_waterFlowUVs[index * 2 + 1];
			speed = static_cast<float>(m_waterFlowSpeeds[index]) / 255.0f;
			return true;
		}

		void Page::RebuildWaterMesh()
		{
			if (!m_waterRenderObject)
			{
				return;
			}

			m_waterRenderObject->Clear();

			// One batch per distinct liquid type present, so a page spanning ocean and lake
			// renders each with its own material. Empty pages and tiles whose quads were all
			// erased yield no batches at all, which matters because ManualTriangleListOperation
			// asserts if an operation is finished with no triangles.
			std::vector<water_mesh::TypeBatch> batches = water_mesh::BucketQuadsByType(GetWaterView());

			// Ocean quads are left out where the ocean is drawn to the horizon by its own renderer, and
			// in a minimap-mode bake that asked to leave them out (the distant-terrain colour bake
			// shows the seabed under the ocean). The minimap itself keeps them.
			const bool skipOcean = m_minimapWaterMode ? !m_minimapIncludesOcean : m_terrain.IsOceanRenderedExternally();
			if (skipOcean)
			{
				batches.erase(std::remove_if(batches.begin(), batches.end(), [](const water_mesh::TypeBatch& batch)
					{
						return batch.type == WaterType::Ocean;
					}), batches.end());
			}

			if (batches.empty())
			{
				return;
			}

			// Each outer vertex step in local page space: TileSize / 8 sub-quads per tile side
			constexpr float quadSize = water_lookup::QuadSize;
			constexpr uint32 pvSide = constants::OuterVerticesPerPageSide;

			// World offset used only for UV tiling so texture is continuous across pages
			const float worldOffsetX = static_cast<float>((m_x - 32) * constants::PageSize);
			const float worldOffsetZ = static_cast<float>((m_z - 32) * constants::PageSize);
			constexpr float uvScale = 1.0f / 16.0f;

			// The minimap material colours water flat; flow data would only tint it.
			const bool useFlow = HasWaterFlow() && !m_minimapWaterMode &&
				m_waterFlowSpeeds.size() == static_cast<size_t>(pvSide) * pvSide;

			// Flow-aligned tangent frame at an outer vertex: the gradients of u and v, by central
			// differences (one-sided at the page border). Where the flow coordinates are useless, usability
			// goes to 0 and the frame back to the one of the world mapping, which still water uses.
			const auto flowFrame = [&](const uint32 vx, const uint32 vz, float& usability)
			{
				const auto uv = [&](const uint32 x, const uint32 z, const uint32 c)
				{
					return m_waterFlowUVs[(static_cast<size_t>(x) + static_cast<size_t>(z) * pvSide) * 2 + c];
				};
				const uint32 x0 = vx > 0 ? vx - 1 : vx;
				const uint32 x1 = vx + 1 < pvSide ? vx + 1 : vx;
				const uint32 z0 = vz > 0 ? vz - 1 : vz;
				const uint32 z1 = vz + 1 < pvSide ? vz + 1 : vz;
				const float sx = static_cast<float>(x1 - x0) * quadSize;
				const float sz = static_cast<float>(z1 - z0) * quadSize;

				VertexFrame frame;
				const Vector3 t((uv(x1, vz, 0) - uv(x0, vz, 0)) / sx, 0.0f, (uv(vx, z1, 0) - uv(vx, z0, 0)) / sz);
				const Vector3 b((uv(x1, vz, 1) - uv(x0, vz, 1)) / sx, 0.0f, (uv(vx, z1, 1) - uv(vx, z0, 1)) / sz);
				// Each quad around the vertex counts on its own and the worst one decides, so a quad with useless
				// coordinates has no flow at any of its corners.
				usability = 1.0f;
				for (uint32 qz = z0; qz < z1; ++qz)
				{
					for (uint32 qx = x0; qx < x1; ++qx)
					{
						constexpr float scale = 1.0f / (quadSize * uvScale);
						usability = std::min(usability, water_mesh::GetFlowUsability(
							(uv(qx + 1, vz, 0) - uv(qx, vz, 0)) * scale, (uv(vx, qz + 1, 0) - uv(vx, qz, 0)) * scale,
							(uv(qx + 1, vz, 1) - uv(qx, vz, 1)) * scale, (uv(vx, qz + 1, 1) - uv(vx, qz, 1)) * scale));
					}
				}
				if (usability > 0.0f)
				{
					const Vector3 tangent = frame.tangent * (1.0f - usability) + t.NormalizedCopy() * usability;
					const Vector3 binormal = frame.binormal * (1.0f - usability) + b.NormalizedCopy() * usability;
					if (tangent.GetSquaredLength() > 1e-4f && binormal.GetSquaredLength() > 1e-4f)
					{
						frame.tangent = tangent.NormalizedCopy();
						frame.binormal = binormal.NormalizedCopy();
					}
				}
				return frame;
			};

			for (const water_mesh::TypeBatch& batch : batches)
			{
				// Resolve material. In minimap mode we deliberately ignore the assigned (translucent)
				// water material: it samples the scene depth/refraction textures which are not bound
				// during minimap generation and would render as garbage or fully transparent. Instead
				// we use an opaque, unlit vertex-colour material so water shows up as a solid blue area.
				MaterialPtr material;
				if (m_minimapWaterMode)
				{
					material = MaterialManager::Get().Load("Editor/MinimapWater.hmat");
				}
				else if (!m_waterMaterialName.empty())
				{
					// An explicit per-page override still wins over the profile table, so every
					// page authored before water profiles existed renders exactly as it did.
					material = MaterialManager::Get().Load(m_waterMaterialName);
				}
				else if (ms_waterMaterialResolver)
				{
					const String resolved = ms_waterMaterialResolver(batch.type);
					if (!resolved.empty())
					{
						material = MaterialManager::Get().Load(resolved);
					}
				}

				if (!material)
				{
					material = MaterialManager::Get().Load("Editor/Wireframe.hmat");
				}

				if (!material)
				{
					continue;
				}

				auto op = m_waterRenderObject->AddTriangleListOperation(material);

				// A two-sided material already renders the surface from below, and with culling off
				// the explicit underside triangles would also draw over the top face from above -
				// lit by their downward normal, which renders the water black.
				const bool emitBottomFaces = water_mesh::ShouldEmitBottomFaces(material->IsTwoSided());

				for (const water_mesh::QuadRef& quad : batch.quads)
				{
					const uint32 pvx0 = quad.tileX * water_lookup::QuadsPerTileSide + quad.qx;
					const uint32 pvz0 = quad.tileZ * water_lookup::QuadsPerTileSide + quad.qz;

					const float yTL = m_waterVertexHeights[ pvx0      + pvz0      * pvSide];
					const float yTR = m_waterVertexHeights[(pvx0 + 1) + pvz0      * pvSide];
					const float yBL = m_waterVertexHeights[ pvx0      + (pvz0+1)  * pvSide];
					const float yBR = m_waterVertexHeights[(pvx0 + 1) + (pvz0+1)  * pvSide];

					// Vertex colour: alpha is the face tag the water graph shades the underside with,
					// red is how deep the water is over the terrain at that corner. The water and
					// terrain outer vertex grids coincide, so the terrain height is exact here. Shore
					// foam keys off this rather than off screen-space depth, which could not tell a
					// shoreline from a swimmer's body just under the surface.
					const float tTL = GetHeightAt(pvx0,     pvz0);
					const float tTR = GetHeightAt(pvx0 + 1, pvz0);
					const float tBL = GetHeightAt(pvx0,     pvz0 + 1);
					const float tBR = GetHeightAt(pvx0 + 1, pvz0 + 1);

					uint32 topTL = water_mesh::MakeWaterVertexColor(water_mesh::TopFaceVertexAlpha, yTL, tTL);
					uint32 topTR = water_mesh::MakeWaterVertexColor(water_mesh::TopFaceVertexAlpha, yTR, tTR);
					uint32 topBL = water_mesh::MakeWaterVertexColor(water_mesh::TopFaceVertexAlpha, yBL, tBL);
					uint32 topBR = water_mesh::MakeWaterVertexColor(water_mesh::TopFaceVertexAlpha, yBR, tBR);

					const float lx1 = pvx0       * quadSize;
					const float lz1 = pvz0       * quadSize;
					const float lx2 = (pvx0 + 1) * quadSize;
					const float lz2 = (pvz0 + 1) * quadSize;

					// Texture coordinates per corner: world space by default; on rivers the authored
					// flow-aligned coordinates, so the water material's +u panning follows the current.
					float texUTL = (worldOffsetX + lx1) * uvScale, texVTL = (worldOffsetZ + lz1) * uvScale;
					float texUTR = (worldOffsetX + lx2) * uvScale, texVTR = texVTL;
					float texUBL = texUTL, texVBL = (worldOffsetZ + lz2) * uvScale;
					float texUBR = texUTR, texVBR = texVBL;
					VertexFrame frameTL, frameTR, frameBL, frameBR;
					if (useFlow)
					{
						const auto flowUV = [&](const uint32 vx, const uint32 vz, float& u, float& v)
						{
							const size_t index = (static_cast<size_t>(vx) + static_cast<size_t>(vz) * pvSide) * 2;
							u = m_waterFlowUVs[index];
							v = m_waterFlowUVs[index + 1];
						};
						flowUV(pvx0, pvz0, texUTL, texVTL);
						flowUV(pvx0 + 1, pvz0, texUTR, texVTR);
						flowUV(pvx0, pvz0 + 1, texUBL, texVBL);
						flowUV(pvx0 + 1, pvz0 + 1, texUBR, texVBR);

						// Tangent frame per vertex from central differences of u and v on the vertex grid:
						// neighbouring quads share it, so the ripple lighting has no seams at quad edges.
						// The authoring keeps the mapping a rotation of the world mapping (same handedness).
						// The flow speed rides in the otherwise unused green byte of the vertex colour.
						const auto addFlow = [&](VertexFrame& frame, uint32& color, const uint32 vx, const uint32 vz)
						{
							float usability = 0.0f;
							frame = flowFrame(vx, vz, usability);
							const float speed = static_cast<float>(m_waterFlowSpeeds[vx + vz * pvSide]) * usability;
							color = (color & ~0x0000FF00u) | (static_cast<uint32>(speed + 0.5f) << 8);
						};
						addFlow(frameTL, topTL, pvx0, pvz0);
						addFlow(frameTR, topTR, pvx0 + 1, pvz0);
						addFlow(frameBL, topBL, pvx0, pvz0 + 1);
						addFlow(frameBR, topBR, pvx0 + 1, pvz0 + 1);
					}

					const Vector3 vTL(lx1, yTL, lz1);
					const Vector3 vTR(lx2, yTR, lz1);
					const Vector3 vBR(lx2, yBR, lz2);
					const Vector3 vBL(lx1, yBL, lz2);

					// Top face (CCW winding = front-facing from above)
					{
						auto& t1 = op->AddTriangle(vTL, vBL, vTR);
						t1.SetUV(0, texUTL, texVTL); t1.SetUV(1, texUBL, texVBL); t1.SetUV(2, texUTR, texVTR);
						t1.SetStartColor(0, topTL); t1.SetStartColor(1, topBL); t1.SetStartColor(2, topTR);
						SetCornerBases(t1, Vector3::UnitY, frameTL, frameBL, frameTR);

						auto& t2 = op->AddTriangle(vTR, vBL, vBR);
						t2.SetUV(0, texUTR, texVTR); t2.SetUV(1, texUBL, texVBL); t2.SetUV(2, texUBR, texVBR);
						t2.SetStartColor(0, topTR); t2.SetStartColor(1, topBL); t2.SetStartColor(2, topBR);
						SetCornerBases(t2, Vector3::UnitY, frameTR, frameBL, frameBR);
					}

					// Bottom face (reversed winding so water is visible from below). Only for
					// single-sided materials, which cull per face.
					if (emitBottomFaces)
					{
						const uint32 bottomTL = water_mesh::MakeWaterVertexColor(water_mesh::BottomFaceVertexAlpha, yTL, tTL);
						const uint32 bottomTR = water_mesh::MakeWaterVertexColor(water_mesh::BottomFaceVertexAlpha, yTR, tTR);
						const uint32 bottomBL = water_mesh::MakeWaterVertexColor(water_mesh::BottomFaceVertexAlpha, yBL, tBL);
						const uint32 bottomBR = water_mesh::MakeWaterVertexColor(water_mesh::BottomFaceVertexAlpha, yBR, tBR);

						auto& t3 = op->AddTriangle(vTR, vBL, vTL);
						t3.SetUV(0, texUTR, texVTR); t3.SetUV(1, texUBL, texVBL); t3.SetUV(2, texUTL, texVTL);
						t3.SetStartColor(0, bottomTR); t3.SetStartColor(1, bottomBL); t3.SetStartColor(2, bottomTL);
						SetCornerBases(t3, Vector3::NegativeUnitY, frameTR, frameBL, frameTL);

						auto& t4 = op->AddTriangle(vBR, vBL, vTR);
						t4.SetUV(0, texUBR, texVBR); t4.SetUV(1, texUBL, texVBL); t4.SetUV(2, texUTR, texVTR);
						t4.SetStartColor(0, bottomBR); t4.SetStartColor(1, bottomBL); t4.SetStartColor(2, bottomTR);
						SetCornerBases(t4, Vector3::NegativeUnitY, frameBR, frameBL, frameTR);
					}
				}
			}
		}

		void Page::SetWaterVisible(const bool visible)
		{
			if (m_waterRenderObject)
			{
				m_waterRenderObject->SetVisible(visible);
			}
		}

		void Page::SetMinimapWaterMode(const bool enabled, const bool includeOcean)
		{
			const bool includesOcean = enabled ? includeOcean : true;
			if (m_minimapWaterMode == enabled && m_minimapIncludesOcean == includesOcean)
			{
				return;
			}

			m_minimapWaterMode = enabled;
			m_minimapIncludesOcean = includesOcean;

			// Rebuild so the water geometry picks up the minimap (or normal) material and colour.
			RebuildWaterMesh();
		}

		bool Page::ReadMCWLChunk(io::Reader& reader, uint32 header, uint32 size)
		{
			// Legacy v1 format: per-tile flat height + type.
			// Convert to new format: all 64 quads present, flat vertex heights.
			uint16 count;
			if (!(reader >> io::read<uint16>(count)))
			{
				ELOG("Failed to read water tile count from page " << m_x << "x" << m_z);
				return false;
			}

			for (uint16 i = 0; i < count; ++i)
			{
				uint16 tileIndex;
				float  height;
				uint8  type;

				if (!(reader >> io::read<uint16>(tileIndex) >> io::read<float>(height) >> io::read<uint8>(type)))
				{
					ELOG("Failed to read water tile entry from page " << m_x << "x" << m_z);
					return false;
				}

				if (tileIndex < static_cast<uint16>(m_waterQuadMasks.size()))
				{
					// Convert: all 64 quads present, uniform flat height across 9x9 vertices
					m_waterQuadMasks[tileIndex] = 0xFFFFFFFFFFFFFFFFULL;
					m_waterTypes[tileIndex]     = type;

					const uint32 tx = tileIndex % constants::TilesPerPage;
					const uint32 tz = tileIndex / constants::TilesPerPage;
					for (uint32 vz = 0; vz <= 8; ++vz)
					{
						for (uint32 vx = 0; vx <= 8; ++vx)
						{
							const uint32 pvx = tx * 8 + vx;
							const uint32 pvz = tz * 8 + vz;
							if (pvx < constants::OuterVerticesPerPageSide && pvz < constants::OuterVerticesPerPageSide)
							{
								m_waterVertexHeights[pvx + pvz * constants::OuterVerticesPerPageSide] = height;
							}
						}
					}
				}
			}

			// Optional material name
			if (reader)
			{
				reader >> io::read_container<uint16>(m_waterMaterialName);
			}

			return reader;
		}

		bool Page::ReadWaterFlowChunk(io::Reader& reader, uint32 header, uint32 size)
		{
			constexpr size_t vertexCount = static_cast<size_t>(constants::OuterVerticesPerPageSide) * constants::OuterVerticesPerPageSide;
			m_waterFlowUVs.assign(vertexCount * 2, 0.0f);
			m_waterFlowSpeeds.assign(vertexCount, 0);
			if (!(reader >> io::read_range(m_waterFlowUVs) >> io::read_range(m_waterFlowSpeeds)))
			{
				ELOG("Failed to read water flow of terrain page " << m_x << "x" << m_z);
				m_waterFlowUVs.clear();
				m_waterFlowSpeeds.clear();
				return false;
			}

			return reader;
		}

		bool Page::ReadMCWQChunk(io::Reader& reader, uint32 header, uint32 size)
		{
			// New v2 water format: sparse quad masks + shared 129x129 vertex heights
			uint16 count;
			if (!(reader >> io::read<uint16>(count)))
			{
				ELOG("Failed to read water quad tile count from page " << m_x << "x" << m_z);
				return false;
			}

			for (uint16 i = 0; i < count; ++i)
			{
				uint16 tileIndex;
				uint8  type;
				uint64 mask;

				if (!(reader >> io::read<uint16>(tileIndex) >> io::read<uint8>(type) >> io::read<uint64>(mask)))
				{
					ELOG("Failed to read water quad tile entry from page " << m_x << "x" << m_z);
					return false;
				}

				if (tileIndex < static_cast<uint16>(m_waterQuadMasks.size()))
				{
					m_waterQuadMasks[tileIndex] = mask;
					m_waterTypes[tileIndex]     = type;
				}
			}

			// Read all page-level water vertex heights (129x129)
			for (float& h : m_waterVertexHeights)
			{
				if (!(reader >> io::read<float>(h)))
				{
					break;
				}
			}

			// Optional material name
			if (reader)
			{
				reader >> io::read_container<uint16>(m_waterMaterialName);
			}

			return reader;
		}

		bool Page::ReadMCVRChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			uint32 version;
			if (!(reader >> io::read<uint32>(version)))
			{
				ELOG("Failed to read tile format version!");
				return false;
			}

			const uint32 versionV1 = 0x01;
			const uint32 versionV2 = 0x02;
			if (version != versionV1 && version != versionV2)
			{
				ELOG("Unsupported file format version detected (detected " << log_hex_digit(version) << ", supported " << log_hex_digit(versionV1) << ", " << log_hex_digit(versionV2) << ")");
				return false;
			}

			m_ignoreUnhandledChunks = true;

			// Register chunk readers based on version
			AddChunkHandler(*constants::MaterialChunk, false, *this, &Page::ReadMCMTChunk);
			if (version == versionV1)
			{
				AddChunkHandler(*constants::VertexChunk, true, *this, &Page::ReadMCVTChunkV1);
				AddChunkHandler(*constants::NormalChunk, true, *this, &Page::ReadMCNMChunkV1);
				AddChunkHandler(*constants::LayerChunk, true, *this, &Page::ReadMCLYChunk);
				AddChunkHandler(*constants::AreaChunk, false, *this, &Page::ReadMCARChunk);
				AddChunkHandler(*constants::VertexShadingChunk, false, *this, &Page::ReadMCVSChunkV1);
			}
			else
			{
				AddChunkHandler(*constants::VertexChunk, true, *this, &Page::ReadMCVTChunk);
				AddChunkHandler(*constants::NormalChunk, true, *this, &Page::ReadMCNMChunk);
				// Inner v2 chunks (optional – absent in files saved before inner-vertex support was added)
				AddChunkHandler(*constants::InnerVertexChunk, false, *this, &Page::ReadMCIVChunk);
				AddChunkHandler(*constants::InnerNormalChunk, false, *this, &Page::ReadMCINChunk);
				AddChunkHandler(*constants::InnerVertexShadingChunk, false, *this, &Page::ReadMCISChunk);
				AddChunkHandler(*constants::HoleChunk, false, *this, &Page::ReadMCHLChunk);
				AddChunkHandler(*constants::LayerChunk, true, *this, &Page::ReadMCLYChunk);
				AddChunkHandler(*constants::AreaChunk, false, *this, &Page::ReadMCARChunk);
				AddChunkHandler(*constants::VertexShadingChunk, false, *this, &Page::ReadMCVSChunk);
				// Water chunks (optional — absent in files without liquid data)
				AddChunkHandler(*constants::WaterChunk,     false, *this, &Page::ReadMCWLChunk); // legacy
				AddChunkHandler(*constants::WaterQuadChunk, false, *this, &Page::ReadMCWQChunk); // current
				AddChunkHandler(*constants::WaterFlowChunk, false, *this, &Page::ReadWaterFlowChunk); // optional river flow
			}

			return reader;
		}

		bool Page::ReadMCARChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			// Read tile zones
			for (auto &zone : m_tileZones)
			{
				reader >> io::read<uint32>(zone);
				if (!reader)
				{
					ELOG("Failed to read tile zones from tile " << m_x << "x" << m_z << "!");
					return false;
				}
			}

			return reader;
		}

		bool Page::ReadMCVSChunk(io::Reader &reader, uint32 header, uint32 size)
		{
			reader >> io::read_range(m_colors);
			return reader;
		}

		void Page::UpdateBoundingBox()
		{
			const Vector3 offset = Vector3(
				static_cast<float>(static_cast<double>(m_x - 32) * constants::PageSize),
				0.0f,
				static_cast<float>(static_cast<double>(m_z - 32) * constants::PageSize));

			// Bounding box
			m_boundingBox = AABB(
				offset,
				offset + Vector3(constants::PageSize, 0.0f, constants::PageSize));

			for (auto &tile : m_Tiles)
			{
				if (!tile)
				{
					continue;
				}

				const auto tileBounds = tile->GetWorldBoundingBox(true);
				m_boundingBox.Combine(tileBounds);
			}
		}

		void Page::UpdateMaterial()
		{
		}
	}
}

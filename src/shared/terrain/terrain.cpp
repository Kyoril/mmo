// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "terrain.h"

#include <algorithm>
#include <set>
#include <utility>
#include <vector>

#include "math/noise.h"
#include "ocean_mask.h"
#include "page.h"
#include "terrain_raycast.h"
#include "tile.h"
#include "game/constants.h"
#include "log/default_log_levels.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/scene.h"

namespace mmo
{
	namespace terrain
	{
		namespace
		{
			/// Converts a world coordinate into the coordinate local to the page that
			/// GetPageIndexByWorldPosition picked, in [0, PageSize]. Subtracting the page origin keeps
			/// it non-negative everywhere; the old `fmod(x + PageSize * pageIndex, PageSize)` went
			/// negative wherever x < -PageSize * pageIndex (the west and south quarter of a map), which
			/// turned into vertex index -1 inside the page.
			float PageLocalCoordinate(const float world, const int32 pageIndex, const uint32 pageCount)
			{
				const double origin = (static_cast<double>(pageIndex) - static_cast<double>(pageCount / 2)) * constants::PageSize;
				return static_cast<float>(std::clamp(static_cast<double>(world) - origin, 0.0, constants::PageSize));
			}
		}

		Terrain::Terrain(Scene &scene, Camera *camera, const uint32 width, const uint32 height)
			: m_pages(width, height), m_scene(scene), m_terrainNode(nullptr), m_camera(camera), m_width(width), m_height(height), m_lastX(255), m_lastZ(255)
		{
			m_terrainNode = m_scene.GetRootSceneNode().CreateChildSceneNode();

			m_defaultMaterial = m_scene.GetDefaultMaterial();
			ASSERT(m_defaultMaterial);

			for (unsigned int i = 0; i < width; i++)
			{
				for (unsigned int j = 0; j < height; j++)
				{
					m_pages(i, j) = std::make_unique<Page>(*this, i, j);
				}
			}
		}

		Terrain::~Terrain()
		{
			m_pages.clear();
			m_scene.DestroySceneNode(*m_terrainNode);
		}

		void Terrain::PreparePage(const uint32 pageX, const uint32 pageY)
		{
			if (pageX >= m_width || pageY >= m_height)
			{
				return;
			}

			m_pages(pageX, pageY)->Prepare();
		}

		void Terrain::LoadPage(const uint32 pageX, const uint32 pageY)
		{
			if (pageX >= m_width || pageY >= m_height)
			{
				return;
			}

			Page *const page = m_pages(pageX, pageY).get();
			if (!page->IsPrepared())
			{
				return;
			}

			page->Load();
		}

		void Terrain::UnloadPage(const uint32 pageX, const uint32 pageY)
		{
			if (pageX >= m_width || pageY >= m_height)
			{
				return;
			}

			m_pages(pageX, pageY)->Unload();
		}

		namespace
		{
			void GetPageAndLocalVertex(const uint32 vertexIndex, uint32 &pageIndex, uint32 &localVertexIndex)
			{
				pageIndex = std::min(vertexIndex / (constants::OuterVerticesPerPageSide - 1), 63u);
				localVertexIndex = (vertexIndex - (pageIndex * (constants::OuterVerticesPerPageSide - 1))) % constants::OuterVerticesPerPageSide;
			}

			void GetPageAndLocalPixel(const uint32 pixelIndex, uint32 &pageIndex, uint32 &localPixelIndex)
			{
				pageIndex = std::min(pixelIndex / (constants::PixelsPerPage - 1), 63u);
				localPixelIndex = (pixelIndex - (pageIndex * (constants::PixelsPerPage - 1))) % constants::PixelsPerPage;
			}
		}

		float Terrain::GetAt(const uint32 x, const uint32 z)
		{
			// Validate indices
			const uint32 totalVertices = m_width * (constants::OuterVerticesPerPageSide - 1) + 1;
			if (x >= totalVertices || z >= totalVertices)
			{
				return 0.0f;
			}

			// Compute page and local vertex indices
			uint32 pageX, pageY, localVertexX, localVertexY;
			GetPageAndLocalVertex(x, pageX, localVertexX);
			GetPageAndLocalVertex(z, pageY, localVertexY);

			// GetPageAndLocalVertex clamps the page index to 63, which only stays inside the
			// page grid while the terrain is the full 64 pages wide. On a smaller terrain a
			// valid vertex index resolves to a page past the end, so this must not be
			// dereferenced blind. Page::GetHeightAt already handles a page that exists but is
			// not resident.
			Page *page = GetPage(pageX, pageY);
			if (!page)
			{
				return 0.0f;
			}

			// Retrieve the height at the local vertex within the page
			return page->GetHeightAt(localVertexX, localVertexY);
		}

		float Terrain::GetSlopeAt(uint32 x, uint32 z)
		{
			// TODO!
			return 0.0f;
		}

		float Terrain::GetHeightAt(const uint32 x, const uint32 z)
		{
			return GetAt(x, z);
		}

		uint32 Terrain::GetColorAt(int x, int z)
		{
			// Outer vertices use non-negative indices; inner vertices are encoded as negative: (-(ix+1), -(iz+1)).
			if (x >= 0 && z >= 0)
			{
				// Validate outer vertex indices
				const uint32 totalOuterVertices = m_width * (constants::OuterVerticesPerPageSide - 1) + 1;
				if (static_cast<uint32>(x) >= totalOuterVertices || static_cast<uint32>(z) >= totalOuterVertices)
				{
					return 0U;
				}

				// Compute page and local outer vertex indices
				uint32 pageX, pageY, localVertexX, localVertexY;
				GetPageAndLocalVertex(static_cast<uint32>(x), pageX, localVertexX);
				GetPageAndLocalVertex(static_cast<uint32>(z), pageY, localVertexY);

				Page *page = GetPage(pageX, pageY);
				return page ? page->GetColorAt(localVertexX, localVertexY) : 0U;
			}

			// Decode inner vertex indices
			const int ix = -(x + 1);
			const int iz = -(z + 1);

			// Validate inner vertex indices (range: [0, width*(OuterVerticesPerPageSide-1) - 1])
			const int maxInnerX = static_cast<int>(m_width * (constants::OuterVerticesPerPageSide - 1) - 1);
			const int maxInnerZ = static_cast<int>(m_height * (constants::OuterVerticesPerPageSide - 1) - 1);
			if (ix < 0 || iz < 0 || ix > maxInnerX || iz > maxInnerZ)
			{
				return 0U;
			}

			const uint32 pageX = static_cast<uint32>(ix) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 pageZ = static_cast<uint32>(iz) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 localInnerX = static_cast<uint32>(ix) % (constants::OuterVerticesPerPageSide - 1);
			const uint32 localInnerZ = static_cast<uint32>(iz) % (constants::OuterVerticesPerPageSide - 1);

			Page *page = GetPage(pageX, pageZ);
			return page ? page->GetInnerColorAt(localInnerX, localInnerZ) : 0U;
		}

		uint32 Terrain::GetLayersAt(const uint32 x, const uint32 z) const
		{
			// Validate indices
			const uint32 TotalVertices = m_width * (constants::PixelsPerPage - 1) + 1;
			if (x >= TotalVertices || z >= TotalVertices)
			{
				return 0;
			}

			// Compute page and local vertex indices
			uint32 pageX, pageY, localVertexX, localVertexY;
			GetPageAndLocalPixel(x, pageX, localVertexX);
			GetPageAndLocalPixel(z, pageY, localVertexY);

			// Retrieve the page at (pageX, pageY)
			Page *page = GetPage(pageX, pageY);
			if (!page)
			{
				return 0;
			}

			// Retrieve the layers at the local pixel within the page
			return page->GetLayersAt(localVertexX, localVertexY);
		}

		void Terrain::SetLayerAt(const uint32 x, const uint32 y, const uint8 layer, const float value) const
		{
			ASSERT(layer < 4);

			// Determine page
			const uint32 TotalVertices = m_width * (constants::PixelsPerPage - 1) + 1;
			if (x >= TotalVertices || y >= TotalVertices)
			{
				return;
			}

			// Compute page and local vertex indices
			uint32 pageX, pageY, localPixelX, localPixelY;
			GetPageAndLocalPixel(x, pageX, localPixelX);
			GetPageAndLocalPixel(y, pageY, localPixelY);

			const bool isLeftEdge = localPixelX == 0 && pageX > 0;
			const bool isTopEdge = localPixelY == 0 && pageY > 0;

			Page *page = GetPage(pageX, pageY);
			if (page &&
				page->IsPrepared())
			{
				page->SetLayerAt(localPixelX, localPixelY, layer, value);
			}

			// Vertex on left edge
			if (isLeftEdge)
			{
				page = GetPage(pageX - 1, pageY);
				if (page &&
					page->IsPrepared())
				{
					page->SetLayerAt(constants::PixelsPerPage - 1, localPixelY, layer, value);
				}
			}

			// Vertex on top edge
			if (isTopEdge)
			{
				page = GetPage(pageX, pageY - 1);
				if (page &&
					page->IsPrepared())
				{
					page->SetLayerAt(localPixelX, constants::PixelsPerPage - 1, layer, value);
				}
			}

			// All four pages!
			if (isLeftEdge && isTopEdge)
			{
				page = GetPage(pageX - 1, pageY - 1);
				if (page &&
					page->IsPrepared())
				{
					page->SetLayerAt(constants::PixelsPerPage - 1, constants::PixelsPerPage - 1, layer, value);
				}
			}
		}

		void Terrain::SetLayersAt(const uint32 x, const uint32 z, const uint32 packed) const
		{
			const uint32 totalPixels = m_width * (constants::PixelsPerPage - 1) + 1;
			if (x >= totalPixels || z >= totalPixels)
			{
				return;
			}

			uint32 pageX, pageY, localPixelX, localPixelY;
			GetPageAndLocalPixel(x, pageX, localPixelX);
			GetPageAndLocalPixel(z, pageY, localPixelY);

			const bool isLeftEdge = localPixelX == 0 && pageX > 0;
			const bool isTopEdge = localPixelY == 0 && pageY > 0;

			Page *page = GetPage(pageX, pageY);
			if (page && page->IsPrepared())
			{
				page->SetLayersAt(localPixelX, localPixelY, packed);
			}

			// Pixel on a left page seam: the left neighbour holds a copy in its last column.
			if (isLeftEdge)
			{
				page = GetPage(pageX - 1, pageY);
				if (page && page->IsPrepared())
				{
					page->SetLayersAt(constants::PixelsPerPage - 1, localPixelY, packed);
				}
			}

			// Pixel on a top page seam: the upper neighbour holds a copy in its last row.
			if (isTopEdge)
			{
				page = GetPage(pageX, pageY - 1);
				if (page && page->IsPrepared())
				{
					page->SetLayersAt(localPixelX, constants::PixelsPerPage - 1, packed);
				}
			}

			// Page corner: the diagonal neighbour holds a copy as well.
			if (isLeftEdge && isTopEdge)
			{
				page = GetPage(pageX - 1, pageY - 1);
				if (page && page->IsPrepared())
				{
					page->SetLayersAt(constants::PixelsPerPage - 1, constants::PixelsPerPage - 1, packed);
				}
			}
		}

		float Terrain::GetSmoothHeightAt(const float x, const float z)
		{
			int32 pageX, pageY;
			if (!GetPageIndexByWorldPosition(Vector3(x, 0.0f, z), pageX, pageY))
			{
				// TODO
				return 0.0f;
			}

			Page *page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				// TODO
				return 0.0f;
			}

			const float value = page->GetSmoothHeightAt(
				PageLocalCoordinate(x, pageX, m_width),
				PageLocalCoordinate(z, pageY, m_height));

			return value;
		}

		float Terrain::GetSurfaceHeightAt(const float x, const float z)
		{
			int32 pageX, pageY;
			if (!GetPageIndexByWorldPosition(Vector3(x, 0.0f, z), pageX, pageY))
			{
				return 0.0f;
			}

			const Page* page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				return 0.0f;
			}

			return page->GetSurfaceHeightAt(PageLocalCoordinate(x, pageX, m_width), PageLocalCoordinate(z, pageY, m_height));
		}

		bool Terrain::TryGetSmoothHeightAt(const float x, const float z, float& outHeight)
		{
			int32 pageX, pageY;
			if (!GetPageIndexByWorldPosition(Vector3(x, 0.0f, z), pageX, pageY))
			{
				return false;
			}

			const Page* page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				return false;
			}

			// Open ocean has no ground at all.
			if (page->IsOceanPlaceholder())
			{
				return false;
			}

			outHeight = page->GetSmoothHeightAt(
				PageLocalCoordinate(x, pageX, m_width),
				PageLocalCoordinate(z, pageY, m_height));

			return true;
		}

		float Terrain::GetLayerValueAt(const float x, const float z, const uint8 layer) const
		{
			if (layer > 3)
			{
				return 0.0f;
			}

			const float halfTerrainWidth = (m_width * constants::PageSize) * 0.5f;
			const float halfTerrainHeight = (m_height * constants::PageSize) * 0.5f;

			// Convert world position to pixel position
			constexpr float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::PixelsPerPage - 1));
			const int32 pixelX = static_cast<int32>((x + halfTerrainWidth) / scale);
			const int32 pixelZ = static_cast<int32>((z + halfTerrainHeight) / scale);

			// Bounds check
			const int32 totalPixels = m_width * (constants::PixelsPerPage - 1) + 1;
			if (pixelX < 0 || pixelX >= totalPixels || pixelZ < 0 || pixelZ >= totalPixels)
			{
				return 0.0f;
			}

			const uint32 layers = GetLayersAt(pixelX, pixelZ);
			const uint8 layerValue = (layers >> (layer * 8)) & 0xFF;
			return layerValue / 255.0f;
		}

		MaterialPtr Terrain::GetBaseMaterialAt(const float x, const float z)
		{
			int32 tileX, tileZ;
			if (!GetTileIndexByWorldPosition(Vector3(x, 0.0f, z), tileX, tileZ))
			{
				return nullptr;
			}

			Tile* tile = GetTile(tileX, tileZ);
			if (!tile)
			{
				return nullptr;
			}

			return tile->GetBaseMaterial();
		}

		Vector3 Terrain::GetVectorAt(uint32 x, uint32 z)
		{
			return Vector3();
		}

		Vector3 Terrain::GetSmoothNormalAt(float x, float z)
		{
			int32 pageX, pageY;
			if (!GetPageIndexByWorldPosition(Vector3(x, 0.0f, z), pageX, pageY))
			{
				// TODO
				return Vector3::UnitY;
			}

			Page *page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				// TODO
				return Vector3::UnitY;
			}

			return page->GetSmoothNormalAt(
				PageLocalCoordinate(x, pageX, m_width),
				PageLocalCoordinate(z, pageY, m_height));
		}

		Vector4 Terrain::GetSmoothColorAt(const float x, const float z)
		{
			int32 pageX, pageY;
			if (!GetPageIndexByWorldPosition(Vector3(x, 0.0f, z), pageX, pageY))
			{
				return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
			}

			const Page* page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				return Vector4(1.0f, 1.0f, 1.0f, 1.0f);
			}

			return page->GetSmoothColorAt(
				PageLocalCoordinate(x, pageX, m_width),
				PageLocalCoordinate(z, pageY, m_height));
		}

		Vector3 Terrain::GetTangentAt(uint32 x, uint32 z)
		{
			return Vector3();
		}

		Tile *Terrain::GetTile(const int32 x, const int32 z)
		{
			// Can that tile possibly exist?
			if (x < 0 || z < 0 || static_cast<uint32>(x) >= m_width * constants::TilesPerPage || static_cast<uint32>(z) >= m_height * constants::TilesPerPage)
			{
				return nullptr;
			}

			const uint32 pageX = x / constants::TilesPerPage;
			const uint32 pageZ = z / constants::TilesPerPage;

			// Check if page is loaded
			Page *page = GetPage(pageX, pageZ);
			if (!page->IsLoaded())
			{
				return nullptr;
			}

			// Normalize tile index
			const uint32 tileX = x % constants::TilesPerPage;
			const uint32 tileY = z % constants::TilesPerPage;
			return page->GetTile(tileX, tileY);
		}

		void Terrain::ForEachLoadedTile(const std::function<void(Tile&)>& callback)
		{
			for (uint32 pageZ = 0; pageZ < m_height; ++pageZ)
			{
				for (uint32 pageX = 0; pageX < m_width; ++pageX)
				{
					Page* page = GetPage(pageX, pageZ);
					if (!page || !page->IsLoaded())
					{
						continue;
					}

					for (uint32 tileY = 0; tileY < constants::TilesPerPage; ++tileY)
					{
						for (uint32 tileX = 0; tileX < constants::TilesPerPage; ++tileX)
						{
							if (Tile* tile = page->GetTile(tileX, tileY))
							{
								callback(*tile);
							}
						}
					}
				}
			}
		}

		Page *Terrain::GetPage(const uint32 x, const uint32 z) const
		{
			if (x >= m_width || z >= m_height)
			{
				return nullptr;
			}

			return m_pages(x, z).get();
		}

		bool Terrain::GetPageIndexByWorldPosition(const Vector3 &position, int32 &x, int32 &y) const
		{
			x = static_cast<int32>(floor(position.x / terrain::constants::PageSize)) + static_cast<int32>(m_width / 2);
			y = static_cast<int32>(floor(position.z / terrain::constants::PageSize)) + static_cast<int32>(m_height / 2);
			return true;
		}

		void Terrain::SetVisible(const bool visible) const
		{
			m_terrainNode->SetVisible(visible, true);
		}

		void Terrain::SetWireframeVisible(const bool visible)
		{
			m_showWireframe = visible;
		}

		void Terrain::SetSeaLevel(const float seaLevel)
		{
			if (m_seaLevel == seaLevel)
			{
				return;
			}

			m_seaLevel = seaLevel;
			NotifyOceanMaskChanged();
			NotifyDataChanged();
		}

		void Terrain::SetDistantStandIn(const uint32 x, const uint32 z, const bool present)
		{
			const uint32 key = x | (z << 16);
			const bool changed = present ? m_distantStandIns.insert(key).second : m_distantStandIns.erase(key) != 0;
			if (!changed)
			{
				return;
			}

			// Only beside a prepared page does the mask look different. Such a page announces itself when it
			// is prepared or released, so the many stand-ins farther out do not cost a rebuild each.
			for (uint32 pageZ = z > 0 ? z - 1 : 0; pageZ <= z + 1; ++pageZ)
			{
				for (uint32 pageX = x > 0 ? x - 1 : 0; pageX <= x + 1; ++pageX)
				{
					if (const Page* page = GetPage(pageX, pageZ); page && page->IsPrepared())
					{
						NotifyOceanMaskChanged();
						return;
					}
				}
			}
		}

		void Terrain::SetOceanRenderedExternally(const bool external)
		{
			if (m_oceanRenderedExternally == external)
			{
				return;
			}

			m_oceanRenderedExternally = external;

			// Pages streamed in later pick the switch up when they build their water; the ones
			// already resident rebuild now.
			for (uint32 x = 0; x < m_width; ++x)
			{
				for (uint32 z = 0; z < m_height; ++z)
				{
					if (Page* page = m_pages(x, z).get(); page && page->IsLoaded())
					{
						page->RebuildWaterMesh();
					}
				}
			}
		}

		void Terrain::BuildOceanMask(const float centerX, const float centerZ, const uint32 texelsPerSide, std::vector<uint8>& outRG, float& outOriginX, float& outOriginZ) const
		{
			const auto resolvePage = [this](const uint32 pageX, const uint32 pageZ)
			{
				ocean_mask::PageSource source;

				const Page* page = GetPage(pageX, pageZ);
				if (!page || !page->IsPrepared())
				{
					// Not streamed in (yet): open ocean, hidden under land by the distant terrain.
					if (m_distantStandIns.count(pageX | (pageZ << 16)) != 0)
					{
						source.state = ocean_mask::PageState::DistantTerrain;
					}
					return source;
				}

				if (page->IsOceanPlaceholder())
				{
					source.state = ocean_mask::PageState::OceanPlaceholder;
					return source;
				}

				source.state = ocean_mask::PageState::Prepared;
				source.water = page->GetWaterView();
				source.heights = page->GetOuterHeights();
				return source;
			};

			ocean_mask::Build(centerX, centerZ, texelsPerSide, m_width, m_height, m_seaLevel, resolvePage, outRG, outOriginX, outOriginZ);
		}

		void Terrain::MaterializeOceanPages(const float minX, const float minZ, const float maxX, const float maxZ) const
		{
			const double halfWidth = static_cast<double>(m_width) * constants::PageSize * 0.5;
			const double halfHeight = static_cast<double>(m_height) * constants::PageSize * 0.5;

			MaterializeOceanPagesInRange(
				static_cast<int32>(std::floor((static_cast<double>(minX) + halfWidth) / constants::PageSize)),
				static_cast<int32>(std::floor((static_cast<double>(minZ) + halfHeight) / constants::PageSize)),
				static_cast<int32>(std::floor((static_cast<double>(maxX) + halfWidth) / constants::PageSize)),
				static_cast<int32>(std::floor((static_cast<double>(maxZ) + halfHeight) / constants::PageSize)));
		}

		void Terrain::MaterializeOceanPagesForGrid(const int32 minX, const int32 minZ, const int32 maxX, const int32 maxZ, const int32 cellsPerPage) const
		{
			if (cellsPerPage <= 0 || maxX < minX || maxZ < minZ)
			{
				return;
			}

			// A sample on a page seam belongs to both pages, and the edit methods write it into both,
			// so the page before a seam sample counts as touched too.
			MaterializeOceanPagesInRange(
				std::max(0, minX - 1) / cellsPerPage,
				std::max(0, minZ - 1) / cellsPerPage,
				std::max(0, maxX) / cellsPerPage,
				std::max(0, maxZ) / cellsPerPage);
		}

		void Terrain::MaterializeOceanPagesInRange(int32 minPageX, int32 minPageZ, int32 maxPageX, int32 maxPageZ) const
		{
			minPageX = std::max(minPageX, 0);
			minPageZ = std::max(minPageZ, 0);
			maxPageX = std::min(maxPageX, static_cast<int32>(m_width) - 1);
			maxPageZ = std::min(maxPageZ, static_cast<int32>(m_height) - 1);

			const float seabedHeight = m_seaLevel - constants::OceanSeabedDepth;

			for (int32 pageZ = minPageZ; pageZ <= maxPageZ; ++pageZ)
			{
				for (int32 pageX = minPageX; pageX <= maxPageX; ++pageX)
				{
					Page* page = GetPage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
					if (page && page->MaterializeOceanPlaceholder(seabedHeight, m_seaLevel))
					{
						ILOG("Terrain page " << pageX << "x" << pageZ << " was open ocean and is now editable terrain (seabed at " << seabedHeight << ")");
					}
				}
			}
		}

		void Terrain::SetWaterVisible(const bool visible)
		{
			m_waterVisible = visible;

			for (uint32 x = 0; x < m_width; ++x)
			{
				for (uint32 y = 0; y < m_height; ++y)
				{
					if (Page* page = m_pages(x, y).get())
					{
						page->SetWaterVisible(visible);
					}
				}
			}
		}

		bool Terrain::GetTileIndexByWorldPosition(const Vector3 &position, int32 &x, int32 &y) const
		{
			const float halfTerrainWidth = (m_width * constants::PageSize) * 0.5f;
			const float halfTerrainHeight = (m_height * constants::PageSize) * 0.5f;

			const int32 px = static_cast<int32>((position.x + halfTerrainWidth) / constants::TileSize);
			const int32 py = static_cast<int32>((position.z + halfTerrainHeight) / constants::TileSize);

			if (px < 0 || py < 0 || static_cast<uint32>(px) >= m_width * constants::TilesPerPage || static_cast<uint32>(py) >= m_height * constants::TilesPerPage)
			{
				return false;
			}

			x = px;
			y = py;
			return true;
		}

		bool Terrain::GetLocalTileIndexByGlobalTileIndex(const int32 globalX, const int32 globalY, int32 &localX, int32 &localY) const
		{
			if (globalX < 0 || globalY < 0 || static_cast<uint32>(globalX) >= m_width * constants::TilesPerPage || static_cast<uint32>(globalY) >= m_height * constants::TilesPerPage)
			{
				return false;
			}

			localX = globalX % static_cast<int32>(constants::TilesPerPage);
			localY = globalY % static_cast<int32>(constants::TilesPerPage);
			return true;
		}

		bool Terrain::GetPageIndexFromGlobalTileIndex(const int32 globalX, const int32 globalY, int32 &pageX, int32 &pageY) const
		{
			if (globalX < 0 || globalY < 0 || static_cast<uint32>(globalX) >= m_width * constants::TilesPerPage || static_cast<uint32>(globalY) >= m_height * constants::TilesPerPage)
			{
				return false;
			}

			pageX = globalX / static_cast<int32>(constants::TilesPerPage);
			pageY = globalY / static_cast<int32>(constants::TilesPerPage);
			return true;
		}

		void Terrain::SetLodEnabled(bool enabled)
		{
			m_lodEnabled = enabled;
		}

		bool Terrain::IsLodEnabled() const
		{
			return m_lodEnabled;
		}

		void Terrain::SetOcclusionCullingEnabled(bool enabled)
		{
			m_occlusionCullingEnabled = enabled;
		}

		void Terrain::SetDebugLodIsVisible(bool visible)
		{
			m_debugLod = visible;
		}

		bool Terrain::IsDebugLodVisible() const
		{
			return m_debugLod;
		}

		void Terrain::SetBaseFileName(const String &name)
		{
			m_baseFileName = name;
		}

		const String &Terrain::GetBaseFileName() const
		{
			return m_baseFileName;
		}

		String Terrain::GetPageFilename(const uint32 x, const uint32 z) const
		{
			return m_baseFileName + "/" + std::to_string(x) + "_" + std::to_string(z) + ".tile";
		}

		String Terrain::GetPageLodFilename(const uint32 x, const uint32 z) const
		{
			return m_baseFileName + "/" + std::to_string(x) + "_" + std::to_string(z) + ".tlod";
		}

		String Terrain::GetPageLodTextureFilename(const uint32 x, const uint32 z) const
		{
			return m_baseFileName + "/" + std::to_string(x) + "_" + std::to_string(z) + "_lod.htex";
		}

		MaterialPtr Terrain::GetDefaultMaterial() const
		{
			return m_defaultMaterial;
		}

		void Terrain::SetDefaultMaterial(MaterialPtr material)
		{
			if (m_defaultMaterial == material)
			{
				return;
			}

			// Tiles without their own material use it, so their paint layers change with it.
			m_defaultMaterial = std::move(material);
			NotifyDataChanged();
		}

		Scene &Terrain::GetScene() const
		{
			return m_scene;
		}

		SceneNode *Terrain::GetNode() const
		{
			ASSERT(m_terrainNode);
			return m_terrainNode;
		}

		uint32 Terrain::GetWidth() const
		{
			return m_width;
		}

		uint32 Terrain::GetHeight() const
		{
			return m_height;
		}

		void Terrain::SetTileSceneQueryFlags(const uint32 mask)
		{
			m_tileSceneQueryFlags = mask;

			// For each page, update the tile selection query
			for (unsigned int i = 0; i < m_width; i++)
			{
				for (unsigned int j = 0; j < m_height; j++)
				{
					m_pages(i, j)->UpdateTileSelectionQuery();
				}
			}
		}

		void Terrain::NotifyCameraPosition(const Vector3& pos)
		{
			// On the first call, arm both detectors without triggering a reset.
			if (!m_cameraPositionInitialized)
			{
				m_lastCameraPosition = pos;
				m_lastResetCameraPosition = pos;
				m_cameraPositionInitialized = true;
				return;
			}

			const Vector3 frameDelta = pos - m_lastCameraPosition;
			const float frameDistSq = frameDelta.Dot(frameDelta);

			const Vector3 anchorDelta = pos - m_lastResetCameraPosition;
			const float anchorDistSq = anchorDelta.Dot(anchorDelta);

			// Trigger reset on either an instantaneous jump (teleport) OR cumulative
			// walk distance from the last reset anchor (covers gradual building exits).
			const bool shouldReset = (frameDistSq > kCameraJumpThresholdSq) ||
			                         (anchorDistSq > kCameraWalkResetThresholdSq);

			if (shouldReset)
			{
				for (uint32 i = 0; i < m_width; ++i)
				{
					for (uint32 j = 0; j < m_height; ++j)
					{
						Page* page = m_pages(i, j).get();
						if (!page || !page->IsPrepared())
						{
							continue;
						}

						for (uint32 x = 0; x < constants::TilesPerPage; ++x)
						{
							for (uint32 y = 0; y < constants::TilesPerPage; ++y)
							{
								Tile* tile = page->GetTile(x, y);
								if (tile)
								{
									tile->ResetOcclusionState();
								}
							}
						}
					}
				}

				m_lastResetCameraPosition = pos;
			}

			m_lastCameraPosition = pos;
		}

		std::pair<bool, Terrain::RayIntersectsResult> Terrain::RayIntersects(const Ray &ray)
		{
			// Cells per page side on the outer-vertex grid (128).
			constexpr int32 cellsPerPage = static_cast<int32>(constants::OuterVerticesPerPageSide) - 1;

			raycast::GridParams params;
			params.cellSize = static_cast<float>(constants::PageSize / static_cast<double>(cellsPerPage));
			params.cellCountX = static_cast<int32>(m_width) * cellsPerPage;
			params.cellCountZ = static_cast<int32>(m_height) * cellsPerPage;
			GetGlobalVertexWorldPosition(0, 0, &params.originX, &params.originZ);

			// The walk crosses long runs of cells belonging to the same page (128 of them per
			// axis), so the page is resolved once per run rather than once per cell. Both the
			// residency test and the page's bounding box are evaluated at that point, which
			// restores the broad phase the old implementation did up front: a page the ray
			// misses entirely rejects all 128 of its cells without a single height fetch.
			Page *cachedPage = nullptr;
			int32 cachedPageX = -1;
			int32 cachedPageZ = -1;
			bool cachedPageUsable = false;
			bool cachedPageIsOcean = false;

			const auto sampler = [&](const int32 cellX, const int32 cellZ, raycast::CellHeights &out)
			{
				const int32 pageX = cellX / cellsPerPage;
				const int32 pageZ = cellZ / cellsPerPage;

				if (pageX != cachedPageX || pageZ != cachedPageZ)
				{
					cachedPageX = pageX;
					cachedPageZ = pageZ;
					cachedPage = GetPage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
					cachedPageIsOcean = cachedPage && cachedPage->IsOceanPlaceholder();
					cachedPageUsable = cachedPage && cachedPage->IsPrepared() &&
						(cachedPageIsOcean || ray.IntersectsAABB(cachedPage->GetBoundingBox()).first);
				}

				if (!cachedPageUsable)
				{
					return false;
				}

				// Open ocean is picked at its surface, so editor brushes and placement can aim at it.
				// The hit carries no tile.
				if (cachedPageIsOcean)
				{
					out.corners[0] = out.corners[1] = out.corners[2] = out.corners[3] = m_seaLevel;
					out.inner = m_seaLevel;
					return true;
				}

				// Read page-local rather than through the global vertex grid. A page stores
				// 129 vertices per side, so a cell's far corners at local index + 1 still land
				// inside this page. Going through the global grid would instead resolve a seam
				// vertex to the *next* page, which returns 0 when that page is not resident and
				// presents the walk with a cliff down to y=0 that is not there. It is also what
				// the renderer does, so the surface tested is the surface drawn.
				const size_t localX = static_cast<size_t>(cellX - pageX * cellsPerPage);
				const size_t localZ = static_cast<size_t>(cellZ - pageZ * cellsPerPage);

				out.corners[0] = cachedPage->GetHeightAt(localX, localZ);
				out.corners[1] = cachedPage->GetHeightAt(localX + 1, localZ);
				out.corners[2] = cachedPage->GetHeightAt(localX, localZ + 1);
				out.corners[3] = cachedPage->GetHeightAt(localX + 1, localZ + 1);

				// The inner vertex is stored and deformed independently of its corners, so it
				// has to be read rather than averaged: averaging picks a surface the renderer
				// never draws.
				out.inner = cachedPage->GetInnerHeightAt(localX, localZ);

				return true;
			};

			const raycast::Result hit = raycast::RaycastHeightGrid(ray, params, sampler);
			if (!hit.hit)
			{
				return std::make_pair(false, RayIntersectsResult(nullptr, Vector3::Zero));
			}

			// The hit cell identifies its page and tile exactly, so no world-position round
			// trip is needed to resolve them.
			constexpr int32 cellsPerTile = static_cast<int32>(constants::OuterVerticesPerTileSide) - 1;
			static_assert(cellsPerTile * static_cast<int32>(constants::TilesPerPage) == cellsPerPage,
				"Tile and page cell counts must agree on the outer-vertex grid");

			Tile *tile = nullptr;
			if (Page *page = GetPage(static_cast<uint32>(hit.cellX / cellsPerPage), static_cast<uint32>(hit.cellZ / cellsPerPage)))
			{
				tile = page->GetTile(
					(hit.cellX % cellsPerPage) / cellsPerTile,
					(hit.cellZ % cellsPerPage) / cellsPerTile);
			}

			return std::make_pair(true, RayIntersectsResult(tile, hit.position));
		}

		void Terrain::GetTerrainVertex(const float x, const float z, uint32 &vertexX, uint32 &vertexZ)
		{
			// Get page coordinate from world coordinate
			const int32 pageX = 32 - static_cast<int32>(floor(x / terrain::constants::PageSize));
			const int32 pageY = 32 - static_cast<int32>(floor(z / terrain::constants::PageSize));

			// Now calculate the offset relative to the pages origin
			const float pageOriginX = pageX * terrain::constants::PageSize;
			const float pageOriginZ = pageY * terrain::constants::PageSize;

			// Now get the vertex scale of the page
			const float scale = static_cast<float>(terrain::constants::PageSize / static_cast<double>(terrain::constants::OuterVerticesPerPageSide - 1));

			vertexX = static_cast<int32>((x - pageOriginX) / scale) + (pageX * constants::OuterVerticesPerPageSide);
			vertexZ = static_cast<int32>((z - pageOriginZ) / scale) + (pageY * constants::OuterVerticesPerPageSide);
		}

		namespace
		{
			float GetBrushIntensityLinear(const float dist, const float innerRadius, const float outerRadius)
			{
				// If the distance is beyond the outer radius, intensity is zero
				if (dist >= outerRadius)
					return 0.0f;

				// If the distance is within the inner radius, intensity is maximum (1.0)
				if (dist <= innerRadius)
					return 1.0f;

				// Otherwise, linearly interpolate between [innerRadius, outerRadius]
				// so that dist = innerRadius => 1.0, dist = outerRadius => 0.0
				float t = (dist - innerRadius) / (outerRadius - innerRadius);
				return 1.0f - t;
			}
		}

		static float GetBrushIntensity(const int x, const int y, const int innerRadius, const int outerRadius)
		{
			float factor = 1.0f;
			float dist = ::sqrt(
				::pow(static_cast<float>(outerRadius - x), 2.0f) +
				::pow(static_cast<float>(outerRadius - y), 2.0f));

			if (dist > innerRadius)
			{
				dist -= innerRadius;
				factor = Clamp<float>(1.0f - (dist / static_cast<float>(outerRadius - innerRadius)), 0.0f, 1.0f);
			}

			return factor;
		}

		void Terrain::Deform(const BrushStroke &stroke, const float innerRadius, const float outerRadius, float power)
		{
			TerrainVertexBrush(stroke, innerRadius, outerRadius, true, &GetBrushIntensityLinear, [this, power](const int32 vx, const int32 vy, const float factor)
							   {
					if (vx >= 0 && vy >= 0)
					{
						// Outer vertex
						float height = GetHeightAt(vx, vy);
						height += (power * factor);
						SetHeightAt(vx, vy, height);
					}
					else
					{
						// Inner vertex (encoded as negative indices)
						const int32 ix = -vx - 1;
						const int32 iz = -vy - 1;
						const uint32 pageX = ix / (constants::OuterVerticesPerPageSide - 1);
						const uint32 pageZ = iz / (constants::OuterVerticesPerPageSide - 1);
						const uint32 localInnerX = ix % (constants::OuterVerticesPerPageSide - 1);
						const uint32 localInnerZ = iz % (constants::OuterVerticesPerPageSide - 1);
						
						Page* page = GetPage(pageX, pageZ);
						if (page && page->IsPrepared())
						{
							float height = page->GetInnerHeightAt(localInnerX, localInnerZ);
							height += (power * factor);
							page->SetInnerHeightAt(localInnerX, localInnerZ, height);
						}
					} });
		}

		void Terrain::ApplyNoise(const BrushStroke &stroke, const float innerRadius, const float outerRadius, const float amplitude, const float frequency, const int octaves, const float persistence)
		{
			TerrainVertexBrush(stroke, innerRadius, outerRadius, true, &GetBrushIntensityLinear, [this, amplitude, frequency, octaves, persistence](const int32 vx, const int32 vy, const float factor)
							   {
				if (vx >= 0 && vy >= 0)
				{
					// Outer vertex — get world position and apply noise displacement
					float worldX = 0.0f, worldZ = 0.0f;
					GetGlobalVertexWorldPosition(vx, vy, &worldX, &worldZ);

					float height = GetHeightAt(vx, vy);
					height += amplitude * factor * noise::fBm(worldX * frequency, worldZ * frequency, octaves, persistence);
					SetHeightAt(vx, vy, height);
				}
				else
				{
					// Inner vertex (encoded as negative indices)
					const int32 ix = -vx - 1;
					const int32 iz = -vy - 1;
					const uint32 pageX = ix / (constants::OuterVerticesPerPageSide - 1);
					const uint32 pageZ = iz / (constants::OuterVerticesPerPageSide - 1);
					const uint32 localInnerX = ix % (constants::OuterVerticesPerPageSide - 1);
					const uint32 localInnerZ = iz % (constants::OuterVerticesPerPageSide - 1);

					Page* page = GetPage(pageX, pageZ);
					if (page && page->IsPrepared())
					{
						// Compute inner vertex world position as average of surrounding outer corners
						float v0x, v0z, v1x, v1z, v2x, v2z, v3x, v3z;
						GetGlobalVertexWorldPosition(ix,     iz,     &v0x, &v0z);
						GetGlobalVertexWorldPosition(ix + 1, iz,     &v1x, &v1z);
						GetGlobalVertexWorldPosition(ix,     iz + 1, &v2x, &v2z);
						GetGlobalVertexWorldPosition(ix + 1, iz + 1, &v3x, &v3z);
						const float worldX = (v0x + v1x + v2x + v3x) * 0.25f;
						const float worldZ = (v0z + v1z + v2z + v3z) * 0.25f;

						float height = page->GetInnerHeightAt(localInnerX, localInnerZ);
						height += amplitude * factor * noise::fBm(worldX * frequency, worldZ * frequency, octaves, persistence);
						page->SetInnerHeightAt(localInnerX, localInnerZ, height);
					}
				} });
		}

		void Terrain::Stamp(const float brushCenterX, const float brushCenterZ, const float outerRadius, const float heightScale, const BrushMaskSampler& maskSampler)
		{
			if (!maskSampler)
			{
				return;
			}

			const float maskExtent = outerRadius * 2.0f;
			const float invMaskExtent = maskExtent > 0.0f ? 1.0f / maskExtent : 0.0f;
			const float maskOriginX = brushCenterX - outerRadius;
			const float maskOriginZ = brushCenterZ - outerRadius;

			// Constant intensity: the mask alone shapes the stamp.
			const auto constantIntensity = [](const float, const float, const float)
			{
				return 1.0f;
			};

			// A stamp is anchored to one footprint by its mask, so it is never swept.
			TerrainVertexBrush(BrushStroke::At(brushCenterX, brushCenterZ), outerRadius, outerRadius, true, constantIntensity,
				[&](const int32 vx, const int32 vy, const float)
				{
					float worldX = 0.0f, worldZ = 0.0f;
					if (vx >= 0 && vy >= 0)
					{
						GetGlobalVertexWorldPosition(vx, vy, &worldX, &worldZ);
					}
					else
					{
						// Inner vertex: world position is the average of the 4 surrounding corners.
						const int32 ix = -vx - 1;
						const int32 iz = -vy - 1;
						float v0x, v0z, v1x, v1z, v2x, v2z, v3x, v3z;
						GetGlobalVertexWorldPosition(ix, iz, &v0x, &v0z);
						GetGlobalVertexWorldPosition(ix + 1, iz, &v1x, &v1z);
						GetGlobalVertexWorldPosition(ix, iz + 1, &v2x, &v2z);
						GetGlobalVertexWorldPosition(ix + 1, iz + 1, &v3x, &v3z);
						worldX = (v0x + v1x + v2x + v3x) * 0.25f;
						worldZ = (v0z + v1z + v2z + v3z) * 0.25f;
					}

					const float u = (worldX - maskOriginX) * invMaskExtent;
					const float v = (worldZ - maskOriginZ) * invMaskExtent;
					const float factor = maskSampler(u, v);
					if (factor == 0.0f)
					{
						return;
					}

					if (vx >= 0 && vy >= 0)
					{
						SetHeightAt(vx, vy, GetHeightAt(vx, vy) + heightScale * factor);
					}
					else
					{
						const int32 ix = -vx - 1;
						const int32 iz = -vy - 1;
						SetInnerHeightAt(ix, iz, GetInnerHeightAt(ix, iz) + heightScale * factor);
					}
				});
		}

		void Terrain::Smooth(const BrushStroke &stroke, const float innerRadius, const float outerRadius, float power)
		{
			// First collect average height value
			float sumHeight = 0.0f;
			uint32 heightCount = 0;
			TerrainVertexBrush(stroke, innerRadius, outerRadius, false, &GetBrushIntensityLinear, [this, &sumHeight, &heightCount](const int32 vx, const int32 vy, float)
							   {
					if (vx >= 0 && vy >= 0)
					{
						// Outer vertex — guard against unprepared pages returning 0
						uint32 pageX2, pageZ2, localVX, localVZ;
						GetPageAndLocalVertex(static_cast<uint32>(vx), pageX2, localVX);
						GetPageAndLocalVertex(static_cast<uint32>(vy), pageZ2, localVZ);
						Page* pg = GetPage(pageX2, pageZ2);
						if (pg && pg->IsPrepared())
						{
							sumHeight += GetHeightAt(vx, vy);
							heightCount++;
						}
					}
					else
					{
						// Inner vertex (encoded as negative indices)
						const int32 ix = -vx - 1;
						const int32 iz = -vy - 1;
						const uint32 pageX = ix / (constants::OuterVerticesPerPageSide - 1);
						const uint32 pageZ = iz / (constants::OuterVerticesPerPageSide - 1);
						const uint32 localInnerX = ix % (constants::OuterVerticesPerPageSide - 1);
						const uint32 localInnerZ = iz % (constants::OuterVerticesPerPageSide - 1);
						
						Page* page = GetPage(pageX, pageZ);
						if (page && page->IsPrepared())
						{
							float height = page->GetInnerHeightAt(localInnerX, localInnerZ);
							sumHeight += height;
							heightCount++;
						}
					} });

			if (heightCount == 0) return;
			const float avgHeight = sumHeight / static_cast<float>(heightCount);
			TerrainVertexBrush(stroke, innerRadius, outerRadius, true, &GetBrushIntensityLinear, [this, avgHeight, power](const int32 vx, const int32 vy, const float factor)
							   {
					if (vx >= 0 && vy >= 0)
					{
						// Outer vertex
						const float height = GetHeightAt(vx, vy);
						float delta = height - avgHeight;
						delta *= factor * power;
						SetHeightAt(vx, vy, height - delta);
					}
					else
					{
						// Inner vertex (encoded as negative indices)
						const int32 ix = -vx - 1;
						const int32 iz = -vy - 1;
						const uint32 pageX = ix / (constants::OuterVerticesPerPageSide - 1);
						const uint32 pageZ = iz / (constants::OuterVerticesPerPageSide - 1);
						const uint32 localInnerX = ix % (constants::OuterVerticesPerPageSide - 1);
						const uint32 localInnerZ = iz % (constants::OuterVerticesPerPageSide - 1);
						
						Page* page = GetPage(pageX, pageZ);
						if (page && page->IsPrepared())
						{
							const float height = page->GetInnerHeightAt(localInnerX, localInnerZ);
							float delta = height - avgHeight;
							delta *= factor * power;
							page->SetInnerHeightAt(localInnerX, localInnerZ, height - delta);
						}
					} });
		}

		void Terrain::Flatten(const BrushStroke &stroke, const float innerRadius, const float outerRadius, const float power,
			const FlattenPlane &plane, const flatten_mode::Type mode, const bool hard)
		{
			// Inner vertices are flattened directly rather than re-interpolated from the corners
			// around them once the corners have moved, which is what this used to do. Interpolation
			// cannot honour the raise/lower gate: a peak stored on an inner vertex would be dragged
			// down to the average of its four flattened corners even in raise-only mode, quietly
			// destroying the detail the mode exists to protect. Against a plane the two agree
			// anyway wherever the gate does not bite, because a plane is linear and interpolating
			// between two points on it lands back on it.
			TerrainVertexBrush(stroke, innerRadius, outerRadius, true, &GetBrushIntensityLinear,
				[this, &plane, power, mode, hard](const int32 vx, const int32 vy, const float factor)
				{
					if (vx >= 0 && vy >= 0)
					{
						// Outer vertex.
						float worldX = 0.0f, worldZ = 0.0f;
						GetGlobalVertexWorldPosition(vx, vy, &worldX, &worldZ);

						const float height = GetHeightAt(vx, vy);
						const float target = plane.HeightAt(worldX, worldZ);
						const float newHeight = FlattenVertexHeight(height, target, factor, power, mode, hard);

						if (newHeight != height)
						{
							SetHeightAt(vx, vy, newHeight);
						}
					}
					else
					{
						// Inner vertex (encoded as negative indices).
						const int32 ix = -vx - 1;
						const int32 iz = -vy - 1;

						// Its world position is the centre of the quad its four corners form.
						float v0x, v0z, v1x, v1z, v2x, v2z, v3x, v3z;
						GetGlobalVertexWorldPosition(ix, iz, &v0x, &v0z);
						GetGlobalVertexWorldPosition(ix + 1, iz, &v1x, &v1z);
						GetGlobalVertexWorldPosition(ix, iz + 1, &v2x, &v2z);
						GetGlobalVertexWorldPosition(ix + 1, iz + 1, &v3x, &v3z);
						const float worldX = (v0x + v1x + v2x + v3x) * 0.25f;
						const float worldZ = (v0z + v1z + v2z + v3z) * 0.25f;

						const float height = GetInnerHeightAt(ix, iz);
						const float target = plane.HeightAt(worldX, worldZ);
						const float newHeight = FlattenVertexHeight(height, target, factor, power, mode, hard);

						if (newHeight != height)
						{
							SetInnerHeightAt(ix, iz, newHeight);
						}
					}
				});
		}

		void Terrain::Paint(const uint8 layer,
 const BrushStroke &stroke, const float innerRadius, const float outerRadius, const float power, const BrushMaskSampler* maskSampler)
		{
			// Footprint origin and inverse extent for mapping pixel world positions to mask UVs.
			const float maskExtent = outerRadius * 2.0f;
			const float invMaskExtent = maskExtent > 0.0f ? 1.0f / maskExtent : 0.0f;
			const float maskOriginX = stroke.toX - outerRadius;
			const float maskOriginZ = stroke.toZ - outerRadius;

			TerrainPixelBrush(stroke, innerRadius, outerRadius, true, &GetBrushIntensityLinear, [&](const int32 vx, const int32 vy, const float radialFactor)
							  {
					float factor = radialFactor;

					// Modulate the radial falloff with the optional brush mask sampled at this pixel.
					if (maskSampler && *maskSampler)
					{
						float worldX, worldZ;
						GetGlobalPixelWorldPosition(vx, vy, &worldX, &worldZ);
						const float u = (worldX - maskOriginX) * invMaskExtent;
						const float v = (worldZ - maskOriginZ) * invMaskExtent;
						factor *= (*maskSampler)(u, v);
						if (factor <= 0.0f)
						{
							return;
						}
					}

					const uint32 layers = GetLayersAt(vx, vy);

					Vector4 lv;
					lv.x = ((layers >> 0) & 0xFF) / 255.0f;
					lv.y = ((layers >> 8) & 0xFF) / 255.0f;
					lv.z = ((layers >> 16) & 0xFF) / 255.0f;
					lv.w = ((layers >> 24) & 0xFF) / 255.0f;

					float value = lv[layer];
					value += power * factor;

					SetLayerAt(vx, vy, layer, Clamp(value, 0.0f, 1.0f)); });
		}

		namespace
		{
			Vector3 BlendColor(const Vector3 &current, const Vector3 &target, const float dt)
			{
				float newR = current.x + (target.x - current.x) * dt;
				float newG = current.y + (target.y - current.y) * dt;
				float newB = current.z + (target.z - current.z) * dt;

				// Clamp to [0, 1]
				newR = Clamp(newR, 0.0f, 1.0f);
				newG = Clamp(newG, 0.0f, 1.0f);
				newB = Clamp(newB, 0.0f, 1.0f);
				return {newR, newG, newB};
			}
		}

		void Terrain::Color(const BrushStroke &stroke, const float innerRadius, const float outerRadius, float power, const uint32 color)
		{
			Vector3 i;
			i.x = ((color >> 0) & 0xFF) / 255.0f;
			i.y = ((color >> 8) & 0xFF) / 255.0f;
			i.z = ((color >> 16) & 0xFF) / 255.0f;

			TerrainVertexBrush(stroke, innerRadius, outerRadius, true, &GetBrushIntensityLinear, [this, power, i](const int32 vx, const int32 vy, const float factor)
							   {
					const uint32 c = GetColorAt(vx, vy);

					Vector3 v;
					v.x = ((c >> 0) & 0xFF) / 255.0f;
					v.y = ((c >> 8) & 0xFF) / 255.0f;
					v.z = ((c >> 16) & 0xFF) / 255.0f;

					// Blend current color with input color based on factor
					const Vector3 blended = BlendColor(v, i, power * factor);

					// Convert back to uint32 BGRA with alpha=0xff
					const uint32 color =
						(static_cast<uint32>(blended.x * 255.0f)) |
						(static_cast<uint32>(blended.y * 255.0f) << 8) |
						(static_cast<uint32>(blended.z * 255.0f) << 16) |
						(0xFF << 24);

					SetColorAt(vx, vy, color); });
		}

		bool Terrain::FillPageColor(const Vector3 &position, const uint32 color) const
		{
			int32 pageX, pageZ;
			if (!GetPageIndexByWorldPosition(position, pageX, pageZ))
			{
				return false;
			}

			MaterializeOceanPagesInRange(pageX, pageZ, pageX, pageZ);

			Page *page = GetPage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
			if (!page || !page->IsPrepared())
			{
				return false;
			}

			for (uint32 z = 0; z < constants::OuterVerticesPerPageSide; ++z)
			{
				for (uint32 x = 0; x < constants::OuterVerticesPerPageSide; ++x)
				{
					page->SetColorAt(x, z, color);
				}
			}

			// Inner vertices carry their own colour and are rendered from it, so a fill that
			// skipped them would leave the painted centre of every cell behind.
			for (uint32 z = 0; z < constants::InnerVerticesPerPageSide; ++z)
			{
				for (uint32 x = 0; x < constants::InnerVerticesPerPageSide; ++x)
				{
					page->SetInnerColorAt(x, z, color);
				}
			}

			page->UpdateTiles(0, 0, constants::OuterVerticesPerPageSide - 1, constants::OuterVerticesPerPageSide - 1);
			return true;
		}

		void Terrain::SetHeightAt(const int x, const int y, const float height) const
		{
			// Determine page
			const uint32 TotalVertices = m_width * (constants::OuterVerticesPerPageSide - 1) + 1;
			if (static_cast<uint32>(x) >= TotalVertices || static_cast<uint32>(y) >= TotalVertices)
			{
				return;
			}

			// Compute page and local vertex indices
			uint32 pageX, pageY, localVertexX, localVertexY;
			GetPageAndLocalVertex(x, pageX, localVertexX);
			GetPageAndLocalVertex(y, pageY, localVertexY);

			const bool isLeftEdge = localVertexX == 0 && pageX > 0;
			const bool isTopEdge = localVertexY == 0 && pageY > 0;

			Page *page = GetPage(pageX, pageY);
			if (page &&
				page->IsPrepared())
			{
				page->SetHeightAt(localVertexX, localVertexY, height);
			}

			// Vertex on left edge
			if (isLeftEdge)
			{
				page = GetPage(pageX - 1, pageY);
				if (page &&
					page->IsPrepared())
				{
					page->SetHeightAt(constants::OuterVerticesPerPageSide - 1, localVertexY, height);
				}
			}

			// Vertex on top edge
			if (isTopEdge)
			{
				page = GetPage(pageX, pageY - 1);
				if (page &&
					page->IsPrepared())
				{
					page->SetHeightAt(localVertexX, constants::OuterVerticesPerPageSide - 1, height);
				}
			}

			// All four pages!
			if (isLeftEdge && isTopEdge)
			{
				page = GetPage(pageX - 1, pageY - 1);
				if (page &&
					page->IsPrepared())
				{
					page->SetHeightAt(constants::OuterVerticesPerPageSide - 1, constants::OuterVerticesPerPageSide - 1, height);
				}
			}
		}

		void Terrain::SetColorAt(const int x, const int y, const uint32 color) const
		{
			// Handle outer vs inner vertices. Outer use non-negative indices; inner are encoded as negative.
			if (x >= 0 && y >= 0)
			{
				// Determine page for outer vertex
				const uint32 totalOuterVertices = m_width * (constants::OuterVerticesPerPageSide - 1) + 1;
				if (static_cast<uint32>(x) >= totalOuterVertices || static_cast<uint32>(y) >= totalOuterVertices)
				{
					return;
				}

				uint32 pageX, pageY, localVertexX, localVertexY;
				GetPageAndLocalVertex(static_cast<uint32>(x), pageX, localVertexX);
				GetPageAndLocalVertex(static_cast<uint32>(y), pageY, localVertexY);

				const bool isLeftEdge = localVertexX == 0 && pageX > 0;
				const bool isTopEdge = localVertexY == 0 && pageY > 0;

				Page *page = GetPage(pageX, pageY);
				if (page && page->IsPrepared())
				{
					page->SetColorAt(localVertexX, localVertexY, color);
				}

				// Mirror across page boundaries for shared outer vertices
				if (isLeftEdge)
				{
					page = GetPage(pageX - 1, pageY);
					if (page && page->IsPrepared())
					{
						page->SetColorAt(constants::OuterVerticesPerPageSide - 1, localVertexY, color);
					}
				}

				if (isTopEdge)
				{
					page = GetPage(pageX, pageY - 1);
					if (page && page->IsPrepared())
					{
						page->SetColorAt(localVertexX, constants::OuterVerticesPerPageSide - 1, color);
					}
				}

				if (isLeftEdge && isTopEdge)
				{
					page = GetPage(pageX - 1, pageY - 1);
					if (page && page->IsPrepared())
					{
						page->SetColorAt(constants::OuterVerticesPerPageSide - 1, constants::OuterVerticesPerPageSide - 1, color);
					}
				}
				return;
			}

			// Inner vertex path
			const int ix = -(x + 1);
			const int iz = -(y + 1);

			const int maxInnerX = static_cast<int>(m_width * (constants::OuterVerticesPerPageSide - 1) - 1);
			const int maxInnerZ = static_cast<int>(m_height * (constants::OuterVerticesPerPageSide - 1) - 1);
			if (ix < 0 || iz < 0 || ix > maxInnerX || iz > maxInnerZ)
			{
				return;
			}

			const uint32 pageX = static_cast<uint32>(ix) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 pageZ = static_cast<uint32>(iz) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 localInnerX = static_cast<uint32>(ix) % (constants::OuterVerticesPerPageSide - 1);
			const uint32 localInnerZ = static_cast<uint32>(iz) % (constants::OuterVerticesPerPageSide - 1);

			Page *page = GetPage(pageX, pageZ);
			if (page && page->IsPrepared())
			{
				page->SetInnerColorAt(localInnerX, localInnerZ, color);
			}
		}

		float Terrain::GetInnerHeightAt(const int32 ix, const int32 iz) const
		{
			const int32 maxInnerX = static_cast<int32>(m_width * (constants::OuterVerticesPerPageSide - 1)) - 1;
			const int32 maxInnerZ = static_cast<int32>(m_height * (constants::OuterVerticesPerPageSide - 1)) - 1;
			if (ix < 0 || iz < 0 || ix > maxInnerX || iz > maxInnerZ)
			{
				return 0.0f;
			}

			const uint32 pageX = static_cast<uint32>(ix) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 pageZ = static_cast<uint32>(iz) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 localX = static_cast<uint32>(ix) % (constants::OuterVerticesPerPageSide - 1);
			const uint32 localZ = static_cast<uint32>(iz) % (constants::OuterVerticesPerPageSide - 1);

			Page* page = GetPage(pageX, pageZ);
			if (!page || !page->IsPrepared())
			{
				return 0.0f;
			}

			return page->GetInnerHeightAt(localX, localZ);
		}

		void Terrain::SetInnerHeightAt(const int32 ix, const int32 iz, const float height) const
		{
			const int32 maxInnerX = static_cast<int32>(m_width * (constants::OuterVerticesPerPageSide - 1)) - 1;
			const int32 maxInnerZ = static_cast<int32>(m_height * (constants::OuterVerticesPerPageSide - 1)) - 1;
			if (ix < 0 || iz < 0 || ix > maxInnerX || iz > maxInnerZ)
			{
				return;
			}

			const uint32 pageX = static_cast<uint32>(ix) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 pageZ = static_cast<uint32>(iz) / (constants::OuterVerticesPerPageSide - 1);
			const uint32 localX = static_cast<uint32>(ix) % (constants::OuterVerticesPerPageSide - 1);
			const uint32 localZ = static_cast<uint32>(iz) % (constants::OuterVerticesPerPageSide - 1);

			Page* page = GetPage(pageX, pageZ);
			if (page && page->IsPrepared())
			{
				page->SetInnerHeightAt(localX, localZ, height);
			}
		}

		bool Terrain::IsHoleAtInnerVertex(const int32 ix, const int32 iz) const
		{
			const int32 maxInnerX = static_cast<int32>(m_width * (constants::OuterVerticesPerPageSide - 1)) - 1;
			const int32 maxInnerZ = static_cast<int32>(m_height * (constants::OuterVerticesPerPageSide - 1)) - 1;
			if (ix < 0 || iz < 0 || ix > maxInnerX || iz > maxInnerZ)
			{
				return false;
			}

			const uint32 pageX = static_cast<uint32>(ix) / constants::InnerVerticesPerPageSide;
			const uint32 pageZ = static_cast<uint32>(iz) / constants::InnerVerticesPerPageSide;
			const uint32 remX = static_cast<uint32>(ix) % constants::InnerVerticesPerPageSide;
			const uint32 remZ = static_cast<uint32>(iz) % constants::InnerVerticesPerPageSide;

			Page* page = GetPage(pageX, pageZ);
			if (!page || !page->IsPrepared())
			{
				return false;
			}

			return page->IsHole(remX / constants::InnerVerticesPerTileSide, remZ / constants::InnerVerticesPerTileSide,
				remX % constants::InnerVerticesPerTileSide, remZ % constants::InnerVerticesPerTileSide);
		}

		void Terrain::SetHoleAtInnerVertex(const int32 ix, const int32 iz, const bool hole) const
		{
			const int32 maxInnerX = static_cast<int32>(m_width * (constants::OuterVerticesPerPageSide - 1)) - 1;
			const int32 maxInnerZ = static_cast<int32>(m_height * (constants::OuterVerticesPerPageSide - 1)) - 1;
			if (ix < 0 || iz < 0 || ix > maxInnerX || iz > maxInnerZ)
			{
				return;
			}

			const uint32 pageX = static_cast<uint32>(ix) / constants::InnerVerticesPerPageSide;
			const uint32 pageZ = static_cast<uint32>(iz) / constants::InnerVerticesPerPageSide;
			const uint32 remX = static_cast<uint32>(ix) % constants::InnerVerticesPerPageSide;
			const uint32 remZ = static_cast<uint32>(iz) % constants::InnerVerticesPerPageSide;

			Page* page = GetPage(pageX, pageZ);
			if (page && page->IsPrepared())
			{
				page->SetHole(remX / constants::InnerVerticesPerTileSide, remZ / constants::InnerVerticesPerTileSide,
					remX % constants::InnerVerticesPerTileSide, remZ % constants::InnerVerticesPerTileSide, hole);
			}
		}

		void Terrain::UpdateInnerVertices(const int fromX, const int fromZ, const int toX, const int toZ)
		{
			// Inner vertices are cell-centered between outer vertices
			// Interpolate inner vertex heights from 4 surrounding outer vertices
			const int minInnerX = std::max(0, fromX);
			const int minInnerZ = std::max(0, fromZ);
			const int maxInnerX = std::min(toX, static_cast<int>(m_width * (constants::OuterVerticesPerPageSide - 1) - 1));
			const int maxInnerZ = std::min(toZ, static_cast<int>(m_height * (constants::OuterVerticesPerPageSide - 1) - 1));

			for (int ix = minInnerX; ix <= maxInnerX; ++ix)
			{
				for (int iz = minInnerZ; iz <= maxInnerZ; ++iz)
				{
					// Get the 4 surrounding outer vertices
					const float h00 = GetHeightAt(ix, iz);
					const float h10 = GetHeightAt(ix + 1, iz);
					const float h01 = GetHeightAt(ix, iz + 1);
					const float h11 = GetHeightAt(ix + 1, iz + 1);

					// Interpolate to get inner vertex height (center of quad)
					const float innerHeight = (h00 + h10 + h01 + h11) * 0.25f;

					// Determine which page this inner vertex belongs to
					const uint32 pageX = ix / (constants::OuterVerticesPerPageSide - 1);
					const uint32 pageZ = iz / (constants::OuterVerticesPerPageSide - 1);
					const uint32 localInnerX = ix % (constants::OuterVerticesPerPageSide - 1);
					const uint32 localInnerZ = iz % (constants::OuterVerticesPerPageSide - 1);

					Page *page = GetPage(pageX, pageZ);
					if (page && page->IsPrepared())
					{
						page->SetInnerHeightAt(localInnerX, localInnerZ, innerHeight);
					}
				}
			}
		}

		TerrainRegionSnapshot Terrain::CaptureRegion(const region_math::VertexRect& rect)
		{
			TerrainRegionSnapshot snap;
			snap.rect = region_math::ClampToBounds(rect, static_cast<int32>(m_width), static_cast<int32>(m_height));
			if (snap.rect.IsEmpty())
			{
				return snap;
			}

			const int32 vx0 = snap.rect.minX;
			const int32 vz0 = snap.rect.minZ;
			const int32 sx = snap.rect.sizeX;
			const int32 sz = snap.rect.sizeZ;

			// Captures are taken before region edits so they can be undone. Over open ocean the edit
			// is about to materialise the pages anyway; doing it first means the snapshot holds the
			// seabed that undo should restore rather than the placeholder's empty answers.
			MaterializeOceanPagesForGrid(vx0, vz0, vx0 + sx, vz0 + sz, static_cast<int32>(constants::OuterVerticesPerPageSide - 1));

			// Outer vertices: heights + colors.
			snap.outerHeights.resize(static_cast<size_t>(sx + 1) * (sz + 1));
			snap.outerColors.resize(snap.outerHeights.size());
			for (int32 z = 0; z <= sz; ++z)
			{
				for (int32 x = 0; x <= sx; ++x)
				{
					const size_t i = static_cast<size_t>(z) * (sx + 1) + x;
					snap.outerHeights[i] = GetHeightAt(vx0 + x, vz0 + z);
					snap.outerColors[i] = GetColorAt(vx0 + x, vz0 + z);
				}
			}

			// Inner vertices: heights + colors + hole flags.
			snap.innerHeights.resize(static_cast<size_t>(sx) * sz);
			snap.innerColors.resize(snap.innerHeights.size());
			snap.holes.resize(snap.innerHeights.size());
			for (int32 z = 0; z < sz; ++z)
			{
				for (int32 x = 0; x < sx; ++x)
				{
					const size_t i = static_cast<size_t>(z) * sx + x;
					const int32 ix = vx0 + x;
					const int32 iz = vz0 + z;
					snap.innerHeights[i] = GetInnerHeightAt(ix, iz);
					snap.innerColors[i] = GetColorAt(-(ix + 1), -(iz + 1));
					snap.holes[i] = IsHoleAtInnerVertex(ix, iz) ? 1 : 0;
				}
			}

			// Splat pixels (padded so pastes at unaligned offsets can resample).
			int32 minPX, minPZ, maxPX, maxPZ;
			region_math::PixelRangePadded(snap.rect, minPX, minPZ, maxPX, maxPZ);
			const int32 maxPixelX = static_cast<int32>(m_width) * region_math::PixelCellsPerPage;
			const int32 maxPixelZ = static_cast<int32>(m_height) * region_math::PixelCellsPerPage;
			minPX = std::clamp(minPX, 0, maxPixelX);
			minPZ = std::clamp(minPZ, 0, maxPixelZ);
			maxPX = std::clamp(maxPX, 0, maxPixelX);
			maxPZ = std::clamp(maxPZ, 0, maxPixelZ);

			snap.minPixelX = minPX;
			snap.minPixelZ = minPZ;
			snap.pixelCountX = maxPX - minPX + 1;
			snap.pixelCountZ = maxPZ - minPZ + 1;
			snap.splatPixels.resize(static_cast<size_t>(snap.pixelCountX) * snap.pixelCountZ);
			for (int32 z = 0; z < snap.pixelCountZ; ++z)
			{
				for (int32 x = 0; x < snap.pixelCountX; ++x)
				{
					snap.splatPixels[static_cast<size_t>(z) * snap.pixelCountX + x] =
						GetLayersAt(minPX + x, minPZ + z);
				}
			}

			// Area IDs of fully covered tiles.
			int32 minTX, minTZ, maxTX, maxTZ;
			if (region_math::TileRangeFullyCovered(snap.rect, minTX, minTZ, maxTX, maxTZ))
			{
				snap.minTileX = minTX;
				snap.minTileZ = minTZ;
				snap.tileCountX = maxTX - minTX + 1;
				snap.tileCountZ = maxTZ - minTZ + 1;
				snap.areaIds.resize(static_cast<size_t>(snap.tileCountX) * snap.tileCountZ);
				for (int32 z = 0; z < snap.tileCountZ; ++z)
				{
					for (int32 x = 0; x < snap.tileCountX; ++x)
					{
						snap.areaIds[static_cast<size_t>(z) * snap.tileCountX + x] =
							GetAreaForTile(minTX + x, minTZ + z);
					}
				}
			}

			return snap;
		}

		void Terrain::ApplyRegion(const TerrainRegionSnapshot& snap, const int32 destMinVertX, const int32 destMinVertZ, const float heightOffset)
		{
			if (!snap.IsValid())
			{
				return;
			}

			const int32 sx = snap.rect.sizeX;
			const int32 sz = snap.rect.sizeZ;
			const int32 maxVertX = static_cast<int32>(m_width) * region_math::CellsPerPage;
			const int32 maxVertZ = static_cast<int32>(m_height) * region_math::CellsPerPage;

			MaterializeOceanPagesForGrid(
				std::max(0, destMinVertX), std::max(0, destMinVertZ),
				std::min(destMinVertX + sx, maxVertX), std::min(destMinVertZ + sz, maxVertZ),
				static_cast<int32>(constants::OuterVerticesPerPageSide - 1));

			// Outer vertices (SetHeightAt / SetColorAt clip out-of-range indices themselves,
			// but skip early to avoid pointless page lookups).
			for (int32 z = 0; z <= sz; ++z)
			{
				const int32 dz = destMinVertZ + z;
				if (dz < 0 || dz > maxVertZ)
				{
					continue;
				}
				for (int32 x = 0; x <= sx; ++x)
				{
					const int32 dx = destMinVertX + x;
					if (dx < 0 || dx > maxVertX)
					{
						continue;
					}
					const size_t i = static_cast<size_t>(z) * (sx + 1) + x;
					SetHeightAt(dx, dz, snap.outerHeights[i] + heightOffset);
					SetColorAt(dx, dz, snap.outerColors[i]);
				}
			}

			// Inner vertices + holes.
			for (int32 z = 0; z < sz; ++z)
			{
				const int32 dz = destMinVertZ + z;
				if (dz < 0 || dz >= maxVertZ)
				{
					continue;
				}
				for (int32 x = 0; x < sx; ++x)
				{
					const int32 dx = destMinVertX + x;
					if (dx < 0 || dx >= maxVertX)
					{
						continue;
					}
					const size_t i = static_cast<size_t>(z) * sx + x;
					SetInnerHeightAt(dx, dz, snap.innerHeights[i] + heightOffset);
					SetColorAt(-(dx + 1), -(dz + 1), snap.innerColors[i]);
					SetHoleAtInnerVertex(dx, dz, snap.holes[i] != 0);
				}
			}

			// Splat coverage: nearest-resample the captured pixels into the destination range.
			const region_math::VertexRect destRect{ destMinVertX, destMinVertZ, sx, sz };
			int32 minPX, minPZ, maxPX, maxPZ;
			region_math::PixelRangeInside(destRect, minPX, minPZ, maxPX, maxPZ);
			const int32 maxPixelX = static_cast<int32>(m_width) * region_math::PixelCellsPerPage;
			const int32 maxPixelZ = static_cast<int32>(m_height) * region_math::PixelCellsPerPage;
			minPX = std::clamp(minPX, 0, maxPixelX);
			minPZ = std::clamp(minPZ, 0, maxPixelZ);
			maxPX = std::clamp(maxPX, 0, maxPixelX);
			maxPZ = std::clamp(maxPZ, 0, maxPixelZ);

			for (int32 pz = minPZ; pz <= maxPZ; ++pz)
			{
				const int32 spz = std::clamp(
					region_math::MapDestPixelToSourcePixel(pz, snap.rect.minZ, destMinVertZ) - snap.minPixelZ,
					0, snap.pixelCountZ - 1);
				for (int32 px = minPX; px <= maxPX; ++px)
				{
					const int32 spx = std::clamp(
						region_math::MapDestPixelToSourcePixel(px, snap.rect.minX, destMinVertX) - snap.minPixelX,
						0, snap.pixelCountX - 1);
					const uint32 packed = snap.splatPixels[static_cast<size_t>(spz) * snap.pixelCountX + spx];
					for (uint8 layer = 0; layer < 4; ++layer)
					{
						SetLayerAt(px, pz, layer, ((packed >> (8 * layer)) & 0xFF) / 255.0f);
					}
				}
			}

			// Area IDs: only destination tiles fully covered by the pasted rect.
			if (snap.tileCountX > 0 && snap.tileCountZ > 0)
			{
				int32 minTX, minTZ, maxTX, maxTZ;
				if (region_math::TileRangeFullyCovered(destRect, minTX, minTZ, maxTX, maxTZ))
				{
					const int32 maxTileX = static_cast<int32>(m_width * constants::TilesPerPage) - 1;
					const int32 maxTileZ = static_cast<int32>(m_height * constants::TilesPerPage) - 1;
					for (int32 tz = std::max(0, minTZ); tz <= std::min(maxTZ, maxTileZ); ++tz)
					{
						const int32 stz = region_math::MapDestTileToSourceTile(tz, snap.rect.minZ, destMinVertZ) - snap.minTileZ;
						if (stz < 0 || stz >= snap.tileCountZ)
						{
							continue;
						}
						for (int32 tx = std::max(0, minTX); tx <= std::min(maxTX, maxTileX); ++tx)
						{
							const int32 stx = region_math::MapDestTileToSourceTile(tx, snap.rect.minX, destMinVertX) - snap.minTileX;
							if (stx < 0 || stx >= snap.tileCountX)
							{
								continue;
							}
							SetAreaForTile(tx, tz, snap.areaIds[static_cast<size_t>(stz) * snap.tileCountX + stx]);
						}
					}
				}
			}

			// Single refresh over the affected region (expanded by one vertex so normals of
			// neighboring cells pick up the new border heights).
			UpdateTiles(
				std::max(0, destMinVertX - 1), std::max(0, destMinVertZ - 1),
				std::min(destMinVertX + sx + 1, maxVertX), std::min(destMinVertZ + sz + 1, maxVertZ));
			UpdateTileCoverage(minPX, minPZ, maxPX, maxPZ);
		}

		void Terrain::FillRegionFromEdges(const region_math::VertexRect& rect)
		{
			const region_math::VertexRect r = region_math::ClampToBounds(rect, static_cast<int32>(m_width), static_cast<int32>(m_height));
			if (r.sizeX < 2 || r.sizeZ < 2)
			{
				// No interior vertices to fill.
				return;
			}

			const int32 vx0 = r.minX;
			const int32 vz0 = r.minZ;
			const int32 sx = r.sizeX;
			const int32 sz = r.sizeZ;

			MaterializeOceanPagesForGrid(vx0, vz0, vx0 + sx, vz0 + sz, static_cast<int32>(constants::OuterVerticesPerPageSide - 1));

			// Copy the border heights first — they are the interpolation source and stay fixed.
			std::vector<float> top(sx + 1), bottom(sx + 1), left(sz + 1), right(sz + 1);
			for (int32 x = 0; x <= sx; ++x)
			{
				top[x] = GetHeightAt(vx0 + x, vz0);
				bottom[x] = GetHeightAt(vx0 + x, vz0 + sz);
			}
			for (int32 z = 0; z <= sz; ++z)
			{
				left[z] = GetHeightAt(vx0, vz0 + z);
				right[z] = GetHeightAt(vx0 + sx, vz0 + z);
			}

			// Interior outer vertices: Coons interpolation + white color.
			for (int32 z = 1; z < sz; ++z)
			{
				const float v = static_cast<float>(z) / sz;
				for (int32 x = 1; x < sx; ++x)
				{
					const float u = static_cast<float>(x) / sx;
					const float h = region_math::CoonsHeight(u, v,
						left[z], right[z], top[x], bottom[x],
						top[0], top[sx], bottom[0], bottom[sx]);
					SetHeightAt(vx0 + x, vz0 + z, h);
					SetColorAt(vx0 + x, vz0 + z, 0xFFFFFFFFu);
				}
			}

			// Inner vertices: regenerate from the new outer heights, reset colors and holes.
			UpdateInnerVertices(vx0, vz0, vx0 + sx - 1, vz0 + sz - 1);
			for (int32 z = 0; z < sz; ++z)
			{
				for (int32 x = 0; x < sx; ++x)
				{
					SetColorAt(-(vx0 + x + 1), -(vz0 + z + 1), 0xFFFFFFFFu);
					SetHoleAtInnerVertex(vx0 + x, vz0 + z, false);
				}
			}

			// Splat coverage: clear all four paint layers so the base material shows.
			int32 minPX, minPZ, maxPX, maxPZ;
			region_math::PixelRangeInside(r, minPX, minPZ, maxPX, maxPZ);
			for (int32 pz = minPZ; pz <= maxPZ; ++pz)
			{
				for (int32 px = minPX; px <= maxPX; ++px)
				{
					for (uint8 layer = 0; layer < 4; ++layer)
					{
						SetLayerAt(px, pz, layer, 0.0f);
					}
				}
			}

			const int32 maxVertX = static_cast<int32>(m_width) * region_math::CellsPerPage;
			const int32 maxVertZ = static_cast<int32>(m_height) * region_math::CellsPerPage;
			UpdateTiles(
				std::max(0, vx0 - 1), std::max(0, vz0 - 1),
				std::min(vx0 + sx + 1, maxVertX), std::min(vz0 + sz + 1, maxVertZ));
			UpdateTileCoverage(minPX, minPZ, maxPX, maxPZ);
		}

		void Terrain::UpdateTiles(const int fromX, const int fromZ, const int toX, const int toZ)
		{
			uint32 fromPageX, fromPageZ, localVertexX, localVertexY;
			GetPageAndLocalVertex(fromX, fromPageX, localVertexX);
			GetPageAndLocalVertex(fromZ, fromPageZ, localVertexY);

			uint32 toPageX, toPageZ, localVertexToX, localVertexToY;
			GetPageAndLocalVertex(toX, toPageX, localVertexToX);
			GetPageAndLocalVertex(toZ, toPageZ, localVertexToY);

			// Iterate through all pages in the area
			for (int32 x = static_cast<int32>(fromPageX); x <= static_cast<int32>(toPageX); x++)
			{
				// Invalid page
				if (static_cast<uint32>(x) >= m_width)
				{
					continue;
				}

				// Get page start vertex (X)
				const int32 pageStartX = std::max<int32>(fromX - x * static_cast<int32>(constants::OuterVerticesPerPageSide - 1), 0);
				const int32 pageEndX = toX - x * static_cast<int32>(constants::OuterVerticesPerPageSide - 1);
				for (int32 z = static_cast<int32>(fromPageZ); z <= static_cast<int32>(toPageZ); z++)
				{
					// Invalid page
					if (static_cast<uint32>(z) >= m_height)
					{
						continue;
					}

					// Get page start vertex (Z)
					const int32 pageStartZ = std::max<int32>(fromZ - z * static_cast<int32>(constants::OuterVerticesPerPageSide - 1), 0);
					const int32 pageEndZ = toZ - z * static_cast<int32>(constants::OuterVerticesPerPageSide - 1);
					// Update the tiles if necessary
					if (Page *page = GetPage(x, z); page != nullptr)
					{
						if (page->IsLoaded())
						{
							page->UpdateTiles(pageStartX, pageStartZ, pageEndX, pageEndZ, false);
						}
					}
				}
			}
		}

		void Terrain::UpdateTileCoverage(const int fromX, const int fromZ, const int toX, const int toZ) const
		{
			uint32 fromPageX, fromPageZ, localVertexX, localVertexY;
			GetPageAndLocalPixel(fromX, fromPageX, localVertexX);
			GetPageAndLocalPixel(fromZ, fromPageZ, localVertexY);

			uint32 toPageX, toPageZ, localVertexToX, localVertexToY;
			GetPageAndLocalPixel(toX, toPageX, localVertexToX);
			GetPageAndLocalPixel(toZ, toPageZ, localVertexToY);

			// Iterate through all pages in the area
			for (int32 x = static_cast<int32>(fromPageX); x <= static_cast<int32>(toPageX); x++)
			{
				// Invalid page
				if (static_cast<uint32>(x) >= m_width)
				{
					continue;
				}

				// Get page start vertex (X)
				const int32 pageStartX = std::max<int32>(fromX - x * static_cast<int32>(constants::PixelsPerPage - 1), 0);
				const int32 pageEndX = toX - x * static_cast<int32>(constants::PixelsPerPage - 1);

				for (int32 z = static_cast<int32>(fromPageZ); z <= static_cast<int32>(toPageZ); z++)
				{
					// Invalid page
					if (static_cast<uint32>(z) >= m_height)
					{
						continue;
					}

					// Get page start vertex (Z)
					const int32 pageStartZ = std::max<int32>(fromZ - z * static_cast<int32>(constants::PixelsPerPage - 1), 0);
					const int32 pageEndZ = toZ - z * static_cast<int32>(constants::PixelsPerPage - 1);

					// Update the tiles if necessary
					if (Page *pPage = GetPage(x, z); pPage != nullptr)
					{
						if (pPage->IsLoaded())
						{
							pPage->UpdateTileCoverage(pageStartX, pageStartZ, pageEndX, pageEndZ);
						}
					}
				}
			}
		}

		void Terrain::SetArea(const Vector3 &position, const uint32 area) const
		{
			// Calculate tile position from world position
			int32 tileX, tileY;
			if (!GetTileIndexByWorldPosition(position, tileX, tileY))
			{
				return;
			}

			SetAreaForTile(tileX, tileY, area);
		}

		void Terrain::SetAreaForTile(const uint32 globalTileX, const uint32 globalTileY, const uint32 area) const
		{
			ASSERT(globalTileX < m_width * constants::TilesPerPage && globalTileY < m_height * constants::TilesPerPage);

			// Determine page from tile
			const uint32 pageX = globalTileX / constants::TilesPerPage;
			const uint32 pageY = globalTileY / constants::TilesPerPage;

			MaterializeOceanPagesInRange(static_cast<int32>(pageX), static_cast<int32>(pageY), static_cast<int32>(pageX), static_cast<int32>(pageY));

			Page *page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				return;
			}

			// Now lets set the actual tile area
			page->SetArea(globalTileX % constants::TilesPerPage, globalTileY % constants::TilesPerPage, area);
		}

		uint32 Terrain::GetArea(const Vector3 &position) const
		{
			// Calculate tile position from world position
			int32 tileX, tileY;
			if (!GetTileIndexByWorldPosition(position, tileX, tileY))
			{
				return 0;
			}

			return GetAreaForTile(tileX, tileY);
		}

		bool Terrain::TryGetAreaForTile(const uint32 globalTileX, const uint32 globalTileY, uint32 &outArea) const
		{
			outArea = 0;

			ASSERT(globalTileX < m_width * constants::TilesPerPage && globalTileY < m_height * constants::TilesPerPage);

			// Determine page from tile
			const uint32 pageX = globalTileX / constants::TilesPerPage;
			const uint32 pageY = globalTileY / constants::TilesPerPage;

			const Page *page = GetPage(pageX, pageY);
			if (!page || !page->IsPrepared())
			{
				return false;
			}

			// Now lets get the actual tile area
			outArea = page->GetArea(globalTileX % constants::TilesPerPage, globalTileY % constants::TilesPerPage);
			return true;
		}

		bool Terrain::TryGetArea(const Vector3 &position, uint32 &outArea) const
		{
			outArea = 0;

			int32 tileX, tileY;
			if (!GetTileIndexByWorldPosition(position, tileX, tileY))
			{
				// Outside the terrain there is nothing to stream in: a known "no area".
				return true;
			}

			return TryGetAreaForTile(static_cast<uint32>(tileX), static_cast<uint32>(tileY), outArea);
		}

		uint32 Terrain::GetAreaForTile(const uint32 globalTileX, const uint32 globalTileY) const
		{
			uint32 area = 0;
			(void)TryGetAreaForTile(globalTileX, globalTileY, area);
			return area;
		}

		void Terrain::SetWireframeMaterial(const MaterialPtr &wireframeMaterial)
		{
			ASSERT(wireframeMaterial);

			// Ensure material instance is created and used
			m_wireframeMaterial = std::make_shared<MaterialInstance>("TerrainGridWireframe", wireframeMaterial);
			m_wireframeMaterial->SetWireframe(true);
		}

		void Terrain::GetGlobalPixelWorldPosition(const int x, const int y, float *out_x, float *out_z) const
		{
			constexpr float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::PixelsPerPage - 1));

			if (out_x)
			{
				const float worldCenterX = static_cast<double>(m_width) / 2.0 * constants::PageSize;
				*out_x = static_cast<float>(x) * scale - worldCenterX;
			}

			if (out_z)
			{
				const float worldCenterY = static_cast<double>(m_height) / 2.0 * constants::PageSize;
				*out_z = static_cast<float>(y) * scale - worldCenterY;
			}
		}

		void Terrain::GetGlobalVertexWorldPosition(const int x, const int y, float *out_x, float *out_z) const
		{
			// Only outer vertices form an addressable grid
			constexpr float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));
			{
				const float worldCenterX = static_cast<float>(static_cast<double>(m_width) / 2.0 * constants::PageSize);
				*out_x = static_cast<float>(x) * scale - worldCenterX;
			}

			if (out_z)
			{
				const float worldCenterY = static_cast<float>(static_cast<double>(m_height) / 2.0 * constants::PageSize);
				*out_z = static_cast<float>(y) * scale - worldCenterY;
			}
		}

		bool Terrain::RayTriangleIntersection(const Ray &ray, const Vector3 &v0, const Vector3 &v1, const Vector3 &v2, float &t, Vector3 &intersectionPoint)
		{
			if (!raycast::IntersectsTriangle(ray, v0, v1, v2, t))
			{
				return false;
			}

			intersectionPoint = ray.origin + ray.GetDirection() * t;
			return true;
		}

		bool Terrain::IsHoleAt(const float x, const float z) const
		{
			const float halfTerrainWidth = (m_width * constants::PageSize) * 0.5f;
			const float halfTerrainHeight = (m_height * constants::PageSize) * 0.5f;

			// Calculate page indices
			const int32 pageX = static_cast<int32>(std::floor((x + halfTerrainWidth) / constants::PageSize));
			const int32 pageZ = static_cast<int32>(std::floor((z + halfTerrainHeight) / constants::PageSize));

			// Bounds check
			if (pageX < 0 || pageX >= static_cast<int32>(m_width) || pageZ < 0 || pageZ >= static_cast<int32>(m_height))
			{
				return true; // Outside terrain bounds - treat as hole
			}

			Page* page = GetPage(pageX, pageZ);
			if (!page || !page->IsPrepared())
			{
				return true; // Page not loaded - treat as hole
			}

			if (page->IsOceanPlaceholder())
			{
				return true; // Open ocean has no ground
			}

			// Calculate local position within page
			const float pageOriginX = pageX * constants::PageSize - halfTerrainWidth;
			const float pageOriginZ = pageZ * constants::PageSize - halfTerrainHeight;
			const float localX = x - pageOriginX;
			const float localZ = z - pageOriginZ;

			// Calculate tile indices within the page
			const uint32 tileX = std::min(static_cast<uint32>(localX / constants::TileSize), static_cast<uint32>(constants::TilesPerPage - 1));
			const uint32 tileZ = std::min(static_cast<uint32>(localZ / constants::TileSize), static_cast<uint32>(constants::TilesPerPage - 1));

			// Calculate position within tile
			const float tileLocalX = localX - tileX * constants::TileSize;
			const float tileLocalZ = localZ - tileZ * constants::TileSize;

			// Calculate inner vertex indices (8 inner vertices per tile side)
			const float innerCellSize = static_cast<float>(constants::TileSize / constants::InnerVerticesPerTileSide);
			const uint32 innerX = std::min(static_cast<uint32>(tileLocalX / innerCellSize), constants::InnerVerticesPerTileSide - 1);
			const uint32 innerZ = std::min(static_cast<uint32>(tileLocalZ / innerCellSize), constants::InnerVerticesPerTileSide - 1);

			return page->IsHole(tileX, tileZ, innerX, innerZ);
		}

		void Terrain::PaintHoles(const BrushStroke &stroke, float radius, bool addHole)
		{
			// Convert brush center from world space to page coordinates
			const float halfTerrainWidth = (m_width * constants::PageSize) * 0.5f;
			const float halfTerrainHeight = (m_height * constants::PageSize) * 0.5f;

			// Calculate affected pages
			const float minX = stroke.MinX() - radius;
			const float maxX = stroke.MaxX() + radius;
			const float minZ = stroke.MinZ() - radius;
			const float maxZ = stroke.MaxZ() + radius;

			const int32 minPageX = std::max(0, static_cast<int32>(std::floor((minX + halfTerrainWidth) / constants::PageSize)));
			const int32 maxPageX = std::min(static_cast<int32>(m_width) - 1, static_cast<int32>(std::floor((maxX + halfTerrainWidth) / constants::PageSize)));
			const int32 minPageZ = std::max(0, static_cast<int32>(std::floor((minZ + halfTerrainHeight) / constants::PageSize)));
			const int32 maxPageZ = std::min(static_cast<int32>(m_height) - 1, static_cast<int32>(std::floor((maxZ + halfTerrainHeight) / constants::PageSize)));

			MaterializeOceanPagesInRange(minPageX, minPageZ, maxPageX, maxPageZ);

			// Process each affected page
			for (int32 pageZ = minPageZ; pageZ <= maxPageZ; ++pageZ)
			{
				for (int32 pageX = minPageX; pageX <= maxPageX; ++pageX)
				{
					Page *page = GetPage(pageX, pageZ);
					if (!page || !page->IsPrepared())
					{
						continue;
					}

					// Iterate through all tiles in this page
					for (uint32 tileY = 0; tileY < constants::TilesPerPage; ++tileY)
					{
						for (uint32 tileX = 0; tileX < constants::TilesPerPage; ++tileX)
						{
							// Check each inner vertex in the tile
							for (uint32 innerY = 0; innerY < constants::InnerVerticesPerTileSide; ++innerY)
							{
								for (uint32 innerX = 0; innerX < constants::InnerVerticesPerTileSide; ++innerX)
								{
									// Calculate global inner vertex position
									const uint32 globalInnerX = pageX * constants::InnerVerticesPerPageSide + tileX * constants::InnerVerticesPerTileSide + innerX;
									const uint32 globalInnerZ = pageZ * constants::InnerVerticesPerPageSide + tileY * constants::InnerVerticesPerTileSide + innerY;

									// Convert to world position (inner vertices are offset by 0.5 from outer vertices)
									constexpr float scale = static_cast<float>(constants::PageSize / static_cast<double>(constants::OuterVerticesPerPageSide - 1));
									const float worldX = (globalInnerX + 0.5f) * scale - halfTerrainWidth;
									const float worldZ = (globalInnerZ + 0.5f) * scale - halfTerrainHeight;

									// Check if this inner vertex is within the swept brush footprint
									if (stroke.DistanceTo(worldX, worldZ) <= radius)
									{
										// Mark or unmark this vertex as a hole
										page->SetHole(tileX, tileY, innerX, innerY, addHole);
									}
								}
							}
						}
					}
				}
			}
		}

		// -----------------------------------------------------------------------
		// Water brush helpers
		// -----------------------------------------------------------------------
		namespace
		{
			// Call fn(page, tileX, tileZ, qx, qz) for every 8x8 water quad whose center
			// is within radius of (cx, cz).
			template <typename Fn>
			void ForEachWaterQuad(Terrain& terrain, float cx, float cz, float radius, Fn fn)
			{
				const float halfW = static_cast<float>(terrain.GetWidth()  * constants::PageSize) * 0.5f;
				const float halfH = static_cast<float>(terrain.GetHeight() * constants::PageSize) * 0.5f;

				const int32 minPageX = std::max(0, static_cast<int32>(std::floor((cx - radius + halfW) / constants::PageSize)));
				const int32 maxPageX = std::min(static_cast<int32>(terrain.GetWidth())  - 1, static_cast<int32>(std::floor((cx + radius + halfW) / constants::PageSize)));
				const int32 minPageZ = std::max(0, static_cast<int32>(std::floor((cz - radius + halfH) / constants::PageSize)));
				const int32 maxPageZ = std::min(static_cast<int32>(terrain.GetHeight()) - 1, static_cast<int32>(std::floor((cz + radius + halfH) / constants::PageSize)));

				constexpr float tileSizeF = static_cast<float>(constants::TileSize);
				constexpr float quadSizeF = tileSizeF / 8.0f;
				const float radiusSq = radius * radius;

				// Editing water over open ocean turns the placeholder pages into real ones first.
				terrain.MaterializeOceanPages(cx - radius, cz - radius, cx + radius, cz + radius);

				for (int32 pz = minPageZ; pz <= maxPageZ; ++pz)
				{
					for (int32 px = minPageX; px <= maxPageX; ++px)
					{
						Page* page = terrain.GetPage(px, pz);
						if (!page)
						{
							continue;
						}

						const float pageOriginX = static_cast<float>((px - 32) * constants::PageSize);
						const float pageOriginZ = static_cast<float>((pz - 32) * constants::PageSize);

						for (uint32 tz = 0; tz < constants::TilesPerPage; ++tz)
						{
							for (uint32 tx = 0; tx < constants::TilesPerPage; ++tx)
							{
								for (uint32 qz = 0; qz < 8; ++qz)
								{
									for (uint32 qx = 0; qx < 8; ++qx)
									{
										// Quad center in world space
										const float qcx = pageOriginX + (tx + (qx + 0.5f) / 8.0f) * tileSizeF;
										const float qcz = pageOriginZ + (tz + (qz + 0.5f) / 8.0f) * tileSizeF;
										const float dx = qcx - cx;
										const float dz = qcz - cz;
										if (dx * dx + dz * dz <= radiusSq)
										{
											fn(*page, tx, tz, qx, qz);
										}
									}
								}
							}
						}
					}
				}
			}

			// Call fn(page, pvx, pvz, worldX, worldZ) for every page outer vertex
			// whose world position is within radius of (cx, cz).
			template <typename Fn>
			void ForEachWaterVertex(Terrain& terrain, float cx, float cz, float radius, Fn fn)
			{
				const float halfW = static_cast<float>(terrain.GetWidth()  * constants::PageSize) * 0.5f;
				const float halfH = static_cast<float>(terrain.GetHeight() * constants::PageSize) * 0.5f;

				const int32 minPageX = std::max(0, static_cast<int32>(std::floor((cx - radius + halfW) / constants::PageSize)));
				const int32 maxPageX = std::min(static_cast<int32>(terrain.GetWidth())  - 1, static_cast<int32>(std::floor((cx + radius + halfW) / constants::PageSize)));
				const int32 minPageZ = std::max(0, static_cast<int32>(std::floor((cz - radius + halfH) / constants::PageSize)));
				const int32 maxPageZ = std::min(static_cast<int32>(terrain.GetHeight()) - 1, static_cast<int32>(std::floor((cz + radius + halfH) / constants::PageSize)));

				constexpr float spacing = static_cast<float>(constants::TileSize) / 8.0f;
				constexpr uint32 pvSide = constants::OuterVerticesPerPageSide;
				const float radiusSq = radius * radius;

				// Editing water over open ocean turns the placeholder pages into real ones first.
				terrain.MaterializeOceanPages(cx - radius, cz - radius, cx + radius, cz + radius);

				for (int32 pz = minPageZ; pz <= maxPageZ; ++pz)
				{
					for (int32 px = minPageX; px <= maxPageX; ++px)
					{
						Page* page = terrain.GetPage(px, pz);
						if (!page)
						{
							continue;
						}

						const float pageOriginX = static_cast<float>((px - 32) * constants::PageSize);
						const float pageOriginZ = static_cast<float>((pz - 32) * constants::PageSize);

						for (uint32 pvz = 0; pvz < pvSide; ++pvz)
						{
							for (uint32 pvx = 0; pvx < pvSide; ++pvx)
							{
								const float worldX = pageOriginX + pvx * spacing;
								const float worldZ = pageOriginZ + pvz * spacing;
								const float dx = worldX - cx;
								const float dz = worldZ - cz;
								if (dx * dx + dz * dz <= radiusSq)
								{
									fn(*page, pvx, pvz, worldX, worldZ);
								}
							}
						}
					}
				}
			}
		}

		float Terrain::GetWaterHeightAtWorldPos(float x, float z) const
		{
			const float halfW = static_cast<float>(m_width  * constants::PageSize) * 0.5f;
			const float halfH = static_cast<float>(m_height * constants::PageSize) * 0.5f;
			const int32 pageX = static_cast<int32>(std::floor((x + halfW) / constants::PageSize));
			const int32 pageZ = static_cast<int32>(std::floor((z + halfH) / constants::PageSize));
			if (pageX < 0 || pageZ < 0 || pageX >= static_cast<int32>(m_width) || pageZ >= static_cast<int32>(m_height))
			{
				return 0.0f;
			}
			const Page* page = GetPage(pageX, pageZ);
			if (!page)
			{
				return 0.0f;
			}

			// Open ocean: the surface is the sea level everywhere.
			if (page->IsOceanPlaceholder())
			{
				return m_seaLevel;
			}

			const float pageOriginX = static_cast<float>((pageX - 32) * constants::PageSize);
			const float pageOriginZ = static_cast<float>((pageZ - 32) * constants::PageSize);
			constexpr float spacing = static_cast<float>(constants::TileSize) / 8.0f;

			// Bilinear interpolation of the water vertex height grid
			const float localX = (x - pageOriginX) / spacing;
			const float localZ = (z - pageOriginZ) / spacing;
			const int pvx0 = std::max(0, std::min(static_cast<int>(localX), static_cast<int>(constants::OuterVerticesPerPageSide) - 2));
			const int pvz0 = std::max(0, std::min(static_cast<int>(localZ), static_cast<int>(constants::OuterVerticesPerPageSide) - 2));

			const float fx = localX - pvx0;
			const float fz = localZ - pvz0;
			const float h00 = page->GetWaterVertexHeight(pvx0,     pvz0);
			const float h10 = page->GetWaterVertexHeight(pvx0 + 1, pvz0);
			const float h01 = page->GetWaterVertexHeight(pvx0,     pvz0 + 1);
			const float h11 = page->GetWaterVertexHeight(pvx0 + 1, pvz0 + 1);

			return h00 * (1.0f - fx) * (1.0f - fz)
			     + h10 * fx           * (1.0f - fz)
			     + h01 * (1.0f - fx)  * fz
			     + h11 * fx           * fz;
		}

		float Terrain::GetWaterFlowSpeedAtWorldPos(float x, float z) const
		{
			const float halfW = static_cast<float>(m_width  * constants::PageSize) * 0.5f;
			const float halfH = static_cast<float>(m_height * constants::PageSize) * 0.5f;
			const int32 pageX = static_cast<int32>(std::floor((x + halfW) / constants::PageSize));
			const int32 pageZ = static_cast<int32>(std::floor((z + halfH) / constants::PageSize));
			if (pageX < 0 || pageZ < 0 || pageX >= static_cast<int32>(m_width) || pageZ >= static_cast<int32>(m_height))
			{
				return 0.0f;
			}

			const Page* page = GetPage(pageX, pageZ);
			if (!page)
			{
				return 0.0f;
			}

			const float pageOriginX = static_cast<float>((pageX - 32) * constants::PageSize);
			const float pageOriginZ = static_cast<float>((pageZ - 32) * constants::PageSize);
			constexpr float spacing = static_cast<float>(constants::TileSize) / 8.0f;

			return water_lookup::SampleFlowSpeed(page->GetWaterFlowSpeeds(), (x - pageOriginX) / spacing, (z - pageOriginZ) / spacing);
		}


		namespace
		{
			/// Resolves a world position to the page containing it and the sub-quad within that page.
			/// Shared by the water presence and type queries so the addressing maths has one
			/// implementation, and that implementation is the one terrain_tests covers.
			struct WaterQuadHit
			{
				const Page* page{ nullptr };
				water_lookup::QuadCoord quad;

				[[nodiscard]] bool IsValid() const { return page != nullptr && quad.valid; }
			};

			WaterQuadHit ResolveWaterQuad(const Terrain& terrain, const float x, const float z)
			{
				WaterQuadHit hit;

				const uint32 width = terrain.GetWidth();
				const uint32 height = terrain.GetHeight();

				const float halfW = static_cast<float>(width * constants::PageSize) * 0.5f;
				const float halfH = static_cast<float>(height * constants::PageSize) * 0.5f;
				const int32 pageX = static_cast<int32>(std::floor((x + halfW) / constants::PageSize));
				const int32 pageZ = static_cast<int32>(std::floor((z + halfH) / constants::PageSize));
				if (pageX < 0 || pageZ < 0 || pageX >= static_cast<int32>(width) || pageZ >= static_cast<int32>(height))
				{
					return hit;
				}

				const Page* page = terrain.GetPage(pageX, pageZ);
				if (!page)
				{
					return hit;
				}

				const float pageOriginX = static_cast<float>((pageX - 32) * constants::PageSize);
				const float pageOriginZ = static_cast<float>((pageZ - 32) * constants::PageSize);

				hit.page = page;
				hit.quad = water_lookup::QuadFromPageLocal(x - pageOriginX, z - pageOriginZ);
				return hit;
			}
		}

		bool Terrain::HasWaterAtWorldPos(float x, float z) const
		{
			const WaterQuadHit hit = ResolveWaterQuad(*this, x, z);
			if (!hit.IsValid())
			{
				return false;
			}

			// Open ocean is water everywhere.
			if (hit.page->IsOceanPlaceholder())
			{
				return true;
			}

			return water_lookup::HasWaterAtQuad(hit.page->GetWaterView(),
				hit.quad.tileX, hit.quad.tileZ, hit.quad.qx, hit.quad.qz);
		}

		WaterType Terrain::GetWaterTypeAtWorldPos(float x, float z) const
		{
			const WaterQuadHit hit = ResolveWaterQuad(*this, x, z);
			if (!hit.IsValid())
			{
				return WaterType::None;
			}

			if (hit.page->IsOceanPlaceholder())
			{
				return WaterType::Ocean;
			}

			const water_lookup::PageWaterView view = hit.page->GetWaterView();

			// Presence is authoritative. A tile keeps its type byte after its quads have been
			// erased, so reporting the type without this check would call dry ground "ocean".
			if (!water_lookup::HasWaterAtQuad(view, hit.quad.tileX, hit.quad.tileZ, hit.quad.qx, hit.quad.qz))
			{
				return WaterType::None;
			}

			return water_lookup::TypeAtTile(view, hit.quad.tileX, hit.quad.tileZ);
		}

		void Terrain::FillWater(float brushCenterX, float brushCenterZ, float radius, float waterHeight, WaterType type)
		{
			std::set<Page*> dirtyPages;

			ForEachWaterQuad(*this, brushCenterX, brushCenterZ, radius,
				[type, waterHeight, &dirtyPages](Page& page, uint32 tx, uint32 tz, uint32 qx, uint32 qz)
				{
					page.SetWaterQuadBit(tx, tz, qx, qz, true);
					if (page.GetWaterType(tx, tz) == WaterType::None)
					{
						page.SetWaterType(tx, tz, type);
					}

					// Set all 4 outer corner vertex heights for this quad
					const uint32 pvx0 = tx * 8 + qx;
					const uint32 pvz0 = tz * 8 + qz;
					page.SetWaterVertexHeight(pvx0,     pvz0,     waterHeight);
					page.SetWaterVertexHeight(pvx0 + 1, pvz0,     waterHeight);
					page.SetWaterVertexHeight(pvx0,     pvz0 + 1, waterHeight);
					page.SetWaterVertexHeight(pvx0 + 1, pvz0 + 1, waterHeight);

					dirtyPages.insert(&page);
				});

			for (Page* p : dirtyPages)
			{
				p->RebuildWaterMesh();
			}
		}

		void Terrain::EraseWater(float brushCenterX, float brushCenterZ, float radius)
		{
			std::set<Page*> dirtyPages;

			ForEachWaterQuad(*this, brushCenterX, brushCenterZ, radius,
				[&dirtyPages](Page& page, uint32 tx, uint32 tz, uint32 qx, uint32 qz)
				{
					page.SetWaterQuadBit(tx, tz, qx, qz, false);
					if (!page.HasWater(tx, tz))
					{
						page.SetWaterType(tx, tz, WaterType::None);
					}
					dirtyPages.insert(&page);
				});

			for (Page* p : dirtyPages)
			{
				p->RebuildWaterMesh();
			}
		}

		void Terrain::RaiseWater(float brushCenterX, float brushCenterZ, float radius, float amount)
		{
			std::set<Page*> dirtyPages;

			ForEachWaterVertex(*this, brushCenterX, brushCenterZ, radius,
				[amount, &dirtyPages](Page& page, uint32 pvx, uint32 pvz, float, float)
				{
					page.SetWaterVertexHeight(pvx, pvz, page.GetWaterVertexHeight(pvx, pvz) + amount);
					dirtyPages.insert(&page);
				});

			for (Page* p : dirtyPages)
			{
				p->RebuildWaterMesh();
			}
		}

		void Terrain::LowerWater(float brushCenterX, float brushCenterZ, float radius, float amount)
		{
			std::set<Page*> dirtyPages;

			ForEachWaterVertex(*this, brushCenterX, brushCenterZ, radius,
				[amount, &dirtyPages](Page& page, uint32 pvx, uint32 pvz, float, float)
				{
					page.SetWaterVertexHeight(pvx, pvz, page.GetWaterVertexHeight(pvx, pvz) - amount);
					dirtyPages.insert(&page);
				});

			for (Page* p : dirtyPages)
			{
				p->RebuildWaterMesh();
			}
		}

		void Terrain::FlattenWater(float brushCenterX, float brushCenterZ, float radius, float height)
		{
			std::set<Page*> dirtyPages;

			ForEachWaterVertex(*this, brushCenterX, brushCenterZ, radius,
				[height, &dirtyPages](Page& page, uint32 pvx, uint32 pvz, float, float)
				{
					page.SetWaterVertexHeight(pvx, pvz, height);
					dirtyPages.insert(&page);
				});

			for (Page* p : dirtyPages)
			{
				p->RebuildWaterMesh();
			}
		}

		void Terrain::RampWater(float startX, float startZ, float endX, float endZ, float radius, float startHeight, float endHeight)
		{
			const float dx  = endX - startX;
			const float dz  = endZ - startZ;
			const float len = std::sqrt(dx * dx + dz * dz);

			if (len < 0.001f)
			{
				FlattenWater((startX + endX) * 0.5f, (startZ + endZ) * 0.5f, radius, (startHeight + endHeight) * 0.5f);
				return;
			}

			const float invLen = 1.0f / len;
			const float dirX   = dx * invLen;
			const float dirZ   = dz * invLen;

			// Search circle covers the entire capsule (half-span + radius)
			const float midX       = (startX + endX) * 0.5f;
			const float midZ       = (startZ + endZ) * 0.5f;
			const float searchRadius = len * 0.5f + radius;

			std::set<Page*> dirtyPages;

			ForEachWaterVertex(*this, midX, midZ, searchRadius,
				[&](Page& page, uint32 pvx, uint32 pvz, float worldX, float worldZ)
				{
					// Project vertex onto ramp axis
					const float relX = worldX - startX;
					const float relZ = worldZ - startZ;
					const float proj = relX * dirX + relZ * dirZ;

					// Nearest point on ramp segment
					const float clampedProj = std::max(0.0f, std::min(proj, len));
					const float nearX = startX + clampedProj * dirX;
					const float nearZ = startZ + clampedProj * dirZ;

					// Perpendicular distance to the segment
					const float perpDx   = worldX - nearX;
					const float perpDz   = worldZ - nearZ;
					const float perpDist = std::sqrt(perpDx * perpDx + perpDz * perpDz);

					if (perpDist <= radius)
					{
						const float t = std::max(0.0f, std::min(proj * invLen, 1.0f));
						page.SetWaterVertexHeight(pvx, pvz, startHeight + (endHeight - startHeight) * t);
						dirtyPages.insert(&page);
					}
				});

			for (Page* p : dirtyPages)
			{
				p->RebuildWaterMesh();
			}
		}

		void Terrain::SetWaterMaterial(float brushCenterX, float brushCenterZ, float radius, const String& materialName)
		{
			const float halfW = static_cast<float>(m_width  * constants::PageSize) * 0.5f;
			const float halfH = static_cast<float>(m_height * constants::PageSize) * 0.5f;

			const float minX = brushCenterX - radius;
			const float maxX = brushCenterX + radius;
			const float minZ = brushCenterZ - radius;
			const float maxZ = brushCenterZ + radius;

			const int32 minPageX = std::max(0, static_cast<int32>(std::floor((minX + halfW) / constants::PageSize)));
			const int32 maxPageX = std::min(static_cast<int32>(m_width)  - 1, static_cast<int32>(std::floor((maxX + halfW) / constants::PageSize)));
			const int32 minPageZ = std::max(0, static_cast<int32>(std::floor((minZ + halfH) / constants::PageSize)));
			const int32 maxPageZ = std::min(static_cast<int32>(m_height) - 1, static_cast<int32>(std::floor((maxZ + halfH) / constants::PageSize)));

			MaterializeOceanPagesInRange(minPageX, minPageZ, maxPageX, maxPageZ);

			for (int32 pageZ = minPageZ; pageZ <= maxPageZ; ++pageZ)
			{
				for (int32 pageX = minPageX; pageX <= maxPageX; ++pageX)
				{
					Page *page = GetPage(pageX, pageZ);
					if (!page || !page->IsPrepared())
					{
						continue;
					}
					page->SetWaterMaterialName(materialName);
					page->RebuildWaterMesh();
				}
			}
		}

		Terrain::WaterFlowResult Terrain::ApplyWaterFlow(const std::vector<terrain_io::water_flow::FlowPath>& paths, const terrain_io::water_flow::FlowSettings& settings,
			const std::vector<terrain_io::water_flow::FlowPath>& previousPaths, const terrain_io::water_flow::FlowSettings& previousSettings,
			const String& riverMaterialName, const bool onlyChanged)
		{
			const float halfW = static_cast<float>(m_width * constants::PageSize) * 0.5f;
			const float halfH = static_cast<float>(m_height * constants::PageSize) * 0.5f;
			const float pageSize = static_cast<float>(constants::PageSize);

			const auto hasAnyWater = [](const Page& page)
			{
				for (uint32 tz = 0; tz < constants::TilesPerPage; ++tz)
				{
					for (uint32 tx = 0; tx < constants::TilesPerPage; ++tx)
					{
						if (page.HasWater(tx, tz))
						{
							return true;
						}
					}
				}
				return false;
			};

			WaterFlowResult result;
			for (uint32 pageZ = 0; pageZ < m_height; ++pageZ)
			{
				for (uint32 pageX = 0; pageX < m_width; ++pageX)
				{
					const float minX = static_cast<float>(pageX) * pageSize - halfW;
					const float minZ = static_cast<float>(pageZ) * pageSize - halfH;
					const bool inReach = terrain_io::water_flow::IsRectInReach(paths, settings, minX, minZ, minX + pageSize, minZ + pageSize);
					const bool wasInReach = terrain_io::water_flow::IsRectInReach(previousPaths, previousSettings, minX, minZ, minX + pageSize, minZ + pageSize);
					if (!inReach && !wasInReach)
					{
						continue;
					}

					Page* page = GetPage(pageX, pageZ);
					if (!page)
					{
						continue;
					}

					// Off-screen pages only need their data, which preparing reads without building any
					// render objects. It stays resident, so the save picks the change up.
					// A page the streamer is still preparing is skipped rather than read half-parsed.
					if (!page->IsPrepared() && (!page->Prepare() || !page->IsPrepared()))
					{
						continue;
					}

					if (inReach && hasAnyWater(*page))
					{
						std::vector<float> uvs;
						std::vector<uint8> speeds;
						terrain_io::water_flow::ComputePageFlow(paths, settings, minX, minZ, uvs, speeds);
						if (onlyChanged && wasInReach && page->HasWaterFlow())
						{
							std::vector<float> previousUVs;
							std::vector<uint8> previousSpeeds;
							terrain_io::water_flow::ComputePageFlow(previousPaths, previousSettings, minX, minZ, previousUVs, previousSpeeds);
							if (uvs == previousUVs && speeds == previousSpeeds)
							{
								continue;
							}
						}
						page->SetWaterFlow(std::move(uvs), std::move(speeds));
						if (!riverMaterialName.empty() && page->GetWaterMaterialName() != riverMaterialName)
						{
							page->SetWaterMaterialName(riverMaterialName);
						}
						page->RebuildWaterMesh();
						++result.pagesWritten;
					}
					else if (page->HasWaterFlow())
					{
						page->ClearWaterFlow();
						page->RebuildWaterMesh();
						++result.pagesCleared;
					}
				}
			}

			return result;
		}

		uint32 Terrain::ClearWaterFlow(const float centerX, const float centerZ, const float radius)
		{
			const float halfW = static_cast<float>(m_width * constants::PageSize) * 0.5f;
			const float halfH = static_cast<float>(m_height * constants::PageSize) * 0.5f;

			const int32 minPageX = std::max(0, static_cast<int32>(std::floor((centerX - radius + halfW) / constants::PageSize)));
			const int32 maxPageX = std::min(static_cast<int32>(m_width) - 1, static_cast<int32>(std::floor((centerX + radius + halfW) / constants::PageSize)));
			const int32 minPageZ = std::max(0, static_cast<int32>(std::floor((centerZ - radius + halfH) / constants::PageSize)));
			const int32 maxPageZ = std::min(static_cast<int32>(m_height) - 1, static_cast<int32>(std::floor((centerZ + radius + halfH) / constants::PageSize)));

			uint32 cleared = 0;
			for (int32 pageZ = minPageZ; pageZ <= maxPageZ; ++pageZ)
			{
				for (int32 pageX = minPageX; pageX <= maxPageX; ++pageX)
				{
					Page* page = GetPage(pageX, pageZ);
					if (page && page->HasWaterFlow())
					{
						page->ClearWaterFlow();
						page->RebuildWaterMesh();
						++cleared;
					}
				}
			}

			return cleared;
		}
	}
}
// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "server_water_map.h"
#include "parallel_load.h"

#include "assets/asset_registry.h"
#include "base/chunk_writer.h"
#include "binary_io/reader.h"
#include "binary_io/stream_source.h"
#include "log/default_log_levels.h"
#include "terrain/constants.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	using namespace terrain;

	namespace
	{
		// Water quad chunk magic — must match terrain::constants::WaterQuadChunk ('QWCM').
		const uint32 s_waterQuadMagic = *MakeChunkMagic('QWCM');

		// Terrain is always a 64x64 page grid with the world origin centered at page (32, 32).
		constexpr int32 PageGridSize = static_cast<int32>(terrain::constants::MaxPages);
		constexpr int32 PageCenter = PageGridSize / 2;

		constexpr uint32 OuterVertsPerPage = terrain::constants::OuterVerticesPerPageSide; // 129

		// World terrain chunk magic — must match the 'RRET' chunk the world editor writes.
		const uint32 s_worldTerrainMagic = *MakeChunkMagic('RRET');

		/// Reads the sea level from the world file's terrain chunk (an optional trailing float after
		/// the has-terrain flag and the default material name). Worlds without it have their sea at 0.
		float ReadWorldSeaLevel(const std::string& mapName)
		{
			const std::string worldFile = "Worlds/" + mapName + "/" + mapName + ".hwld";
			if (!AssetRegistry::HasFile(worldFile))
			{
				return terrain::constants::DefaultSeaLevel;
			}

			auto file = AssetRegistry::OpenFile(worldFile);
			if (!file)
			{
				return terrain::constants::DefaultSeaLevel;
			}

			io::StreamSource source{ *file };
			io::Reader reader{ source };
			while (reader)
			{
				uint32 chunkId = 0, chunkSize = 0;
				if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize)))
				{
					break;
				}

				if (chunkId != s_worldTerrainMagic)
				{
					reader >> io::skip(chunkSize);
					continue;
				}

				uint8 hasTerrain = 0;
				std::string defaultMaterial;
				if (!(reader >> io::read<uint8>(hasTerrain) >> io::read_container<uint16>(defaultMaterial)))
				{
					break;
				}

				float seaLevel = terrain::constants::DefaultSeaLevel;
				if (chunkSize >= sizeof(uint8) + sizeof(uint16) + defaultMaterial.size() + sizeof(float))
				{
					reader >> io::read<float>(seaLevel);
				}
				return std::isfinite(seaLevel) ? seaLevel : terrain::constants::DefaultSeaLevel;
			}

			return terrain::constants::DefaultSeaLevel;
		}
	}

	ServerWaterMap::ServerWaterMap(const std::string& mapName, const std::atomic<bool>* stop)
		: m_pageFileExists(terrain::constants::MaxPagesSquared, false)
		, m_seaLevel(ReadWorldSeaLevel(mapName))
	{
		struct PageFile
		{
			uint32 index = 0;
			std::string name;
			std::optional<PageWater> water;
		};

		std::vector<PageFile> files;
		for (uint32 z = 0; z < terrain::constants::MaxPages; ++z)
		{
			for (uint32 x = 0; x < terrain::constants::MaxPages; ++x)
			{
				// Runtime page-file naming convention (see terrain::Page::GetPageFilename).
				std::string pageFile = "Worlds/" + mapName + "/" + mapName + "/Terrain/" + std::to_string(x) + "_" + std::to_string(z) + ".tile";
				if (AssetRegistry::HasFile(pageFile))
				{
					files.push_back({ x + z * terrain::constants::MaxPages, std::move(pageFile), std::nullopt });
				}
			}
		}

		ParallelLoad(files.size(), stop, [&files](const size_t i) { files[i].water = LoadPage(files[i].name); });

		m_hasTerrain = !files.empty();
		for (PageFile& file : files)
		{
			m_pageFileExists[file.index] = true;
			if (file.water)
			{
				m_pages.emplace(file.index, std::move(*file.water));
			}
		}

		if (!m_hasTerrain)
		{
			WLOG("ServerWaterMap: no water data found for map '" << mapName
				<< "' — swim validation will reject all start-swim attempts on this map");
		}
		else
		{
			DLOG("ServerWaterMap: loaded water data from " << m_pages.size()
				<< " page(s) for map '" << mapName << "'");
		}
	}

	std::optional<ServerWaterMap::PageWater> ServerWaterMap::LoadPage(const std::string& pageFile)
	{
		auto file = AssetRegistry::OpenFile(pageFile);
		if (!file)
		{
			return std::nullopt;
		}

		io::StreamSource source{ *file };
		io::Reader reader{ source };

		while (reader)
		{
			uint32 chunkId = 0, chunkSize = 0;
			if (!(reader >> io::read<uint32>(chunkId) >> io::read<uint32>(chunkSize)))
			{
				break;
			}

			if (chunkId != s_waterQuadMagic)
			{
				reader >> io::skip(chunkSize);
				continue;
			}

			// Parse the water quad chunk (layout written by terrain::Page::Save):
			//   uint16 count
			//   count × { uint16 tileIdx, uint8 waterType, uint64 quadMask }
			//   OuterVerticesPerPageSide^2 × float (water surface vertex heights)
			//   dynamic_range<uint16> material name (ignored)
			PageWater pageWater;

			uint16 count = 0;
			if (!(reader >> io::read<uint16>(count)))
			{
				return std::nullopt;
			}

			bool anyWater = false;
			for (uint16 i = 0; i < count; ++i)
			{
				uint16 tileIdx = 0;
				uint8 waterType = 0;
				uint64 mask = 0;
				if (!(reader >> io::read<uint16>(tileIdx) >> io::read<uint8>(waterType) >> io::read<uint64>(mask)))
				{
					return std::nullopt;
				}

				if (tileIdx >= pageWater.quadMasks.size())
				{
					WLOG("ServerWaterMap: the water of " << pageFile << " names tile " << tileIdx << ", which a page does not have, ignoring the page's water");
					return std::nullopt;
				}

				if (mask != 0)
				{
					pageWater.quadMasks[tileIdx] = mask;
					anyWater = true;
				}
			}

			// One bulk read: going through io::read<float> per vertex costs an istream call each,
			// which for a large map added up to a second of world instance startup.
			pageWater.vertexHeights.resize(static_cast<size_t>(OuterVertsPerPage) * OuterVertsPerPage, 0.0f);
			const size_t heightBytes = pageWater.vertexHeights.size() * sizeof(float);
			if (source.read(reinterpret_cast<char*>(pageWater.vertexHeights.data()), heightBytes) != heightBytes)
			{
				return std::nullopt;
			}

			// io::read<float> rejected non-finite values; keep that guarantee.
			if (std::any_of(pageWater.vertexHeights.begin(), pageWater.vertexHeights.end(), [](const float h) { return !std::isfinite(h); }))
			{
				return std::nullopt;
			}

			// Same height everywhere? Then one value says it all. Compared exactly: a page that is
			// only almost flat keeps its heights.
			pageWater.flatHeight = pageWater.vertexHeights.front();
			if (std::all_of(pageWater.vertexHeights.begin(), pageWater.vertexHeights.end(), [&pageWater](const float h) { return h == pageWater.flatHeight; }))
			{
				pageWater.vertexHeights = std::vector<float>();
			}

			// Material name and any remaining bytes of this chunk are not needed server-side.
			if (!anyWater)
			{
				return std::nullopt;
			}

			return pageWater;
		}

		return std::nullopt;
	}

	const ServerWaterMap::PageWater* ServerWaterMap::GetPage(const uint32 pageX, const uint32 pageZ) const
	{
		const auto it = m_pages.find(pageX + pageZ * terrain::constants::MaxPages);
		return (it != m_pages.end()) ? &it->second : nullptr;
	}

	bool ServerWaterMap::IsOpenOcean(const int32 pageX, const int32 pageZ) const
	{
		if (!m_hasTerrain)
		{
			return false;
		}

		if (pageX < 0 || pageZ < 0 || pageX >= PageGridSize || pageZ >= PageGridSize)
		{
			return true;
		}

		return !m_pageFileExists[static_cast<size_t>(pageX) + static_cast<size_t>(pageZ) * terrain::constants::MaxPages];
	}

	bool ServerWaterMap::HasWater(const float x, const float z) const
	{
		const float halfW = static_cast<float>(PageGridSize * terrain::constants::PageSize) * 0.5f;
		const int32 pageX = static_cast<int32>(std::floor((x + halfW) / terrain::constants::PageSize));
		const int32 pageZ = static_cast<int32>(std::floor((z + halfW) / terrain::constants::PageSize));
		if (IsOpenOcean(pageX, pageZ))
		{
			return true;
		}

		if (pageX < 0 || pageZ < 0 || pageX >= PageGridSize || pageZ >= PageGridSize)
		{
			return false;
		}

		const PageWater* page = GetPage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
		if (!page)
		{
			return false;
		}

		const float pageOriginX = static_cast<float>((pageX - PageCenter) * terrain::constants::PageSize);
		const float pageOriginZ = static_cast<float>((pageZ - PageCenter) * terrain::constants::PageSize);
		const float tileSizeF = static_cast<float>(terrain::constants::TileSize);
		const float quadSizeF = tileSizeF / 8.0f;

		const auto tileX = static_cast<uint32>((x - pageOriginX) / tileSizeF);
		const auto tileZ = static_cast<uint32>((z - pageOriginZ) / tileSizeF);
		if (tileX >= terrain::constants::TilesPerPage || tileZ >= terrain::constants::TilesPerPage)
		{
			return false;
		}

		const float tileLocalX = (x - pageOriginX) - tileX * tileSizeF;
		const float tileLocalZ = (z - pageOriginZ) - tileZ * tileSizeF;
		const uint32 qx = std::min(static_cast<uint32>(tileLocalX / quadSizeF), 7u);
		const uint32 qz = std::min(static_cast<uint32>(tileLocalZ / quadSizeF), 7u);

		return (page->quadMasks[tileX + tileZ * terrain::constants::TilesPerPage] & (1ULL << (qx + qz * 8))) != 0;
	}

	bool ServerWaterMap::GetWaterSurface(const float x, const float z, float& outSurfaceY) const
	{
		if (!HasWater(x, z))
		{
			return false;
		}

		const float halfW = static_cast<float>(PageGridSize * terrain::constants::PageSize) * 0.5f;
		const int32 pageX = static_cast<int32>(std::floor((x + halfW) / terrain::constants::PageSize));
		const int32 pageZ = static_cast<int32>(std::floor((z + halfW) / terrain::constants::PageSize));
		if (IsOpenOcean(pageX, pageZ))
		{
			outSurfaceY = m_seaLevel;
			return true;
		}

		const PageWater* page = GetPage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
		if (!page)
		{
			return false;
		}

		if (page->vertexHeights.empty())
		{
			outSurfaceY = page->flatHeight;
			return true;
		}

		const float pageOriginX = static_cast<float>((pageX - PageCenter) * terrain::constants::PageSize);
		const float pageOriginZ = static_cast<float>((pageZ - PageCenter) * terrain::constants::PageSize);
		const float spacing = static_cast<float>(terrain::constants::TileSize) / 8.0f;

		// Bilinear interpolation over the page's water vertex height grid.
		const float localX = (x - pageOriginX) / spacing;
		const float localZ = (z - pageOriginZ) / spacing;
		const int pvx0 = std::max(0, std::min(static_cast<int>(localX), static_cast<int>(OuterVertsPerPage) - 2));
		const int pvz0 = std::max(0, std::min(static_cast<int>(localZ), static_cast<int>(OuterVertsPerPage) - 2));

		const float fx = localX - pvx0;
		const float fz = localZ - pvz0;

		auto vh = [&](const int vx, const int vz) -> float
		{
			return page->vertexHeights[static_cast<size_t>(vx) + static_cast<size_t>(vz) * OuterVertsPerPage];
		};

		const float h00 = vh(pvx0, pvz0);
		const float h10 = vh(pvx0 + 1, pvz0);
		const float h01 = vh(pvx0, pvz0 + 1);
		const float h11 = vh(pvx0 + 1, pvz0 + 1);

		outSurfaceY = h00 * (1.0f - fx) * (1.0f - fz)
			+ h10 * fx * (1.0f - fz)
			+ h01 * (1.0f - fx) * fz
			+ h11 * fx * fz;
		return true;
	}
}

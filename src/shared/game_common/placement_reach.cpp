// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "placement_reach.h"

#include "base/chunk_writer.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"
#include "terrain/constants.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace mmo
{
	namespace
	{
		const ChunkMagic PlacementReachChunk = MakeChunkMagic('WRCH');

		constexpr uint32 PlacementReachVersion = 1;

		constexpr float pageSize = static_cast<float>(terrain::constants::PageSize);

		/// @brief Index of the page a world coordinate lies in, held inside the world.
		uint8 getPage(const float coordinate)
		{
			constexpr int32 last = static_cast<int32>(terrain::constants::MaxPages) - 1;
			constexpr float limit = pageSize * static_cast<float>(terrain::constants::MaxPages);
			const float inRange = std::clamp(coordinate, -limit, limit);
			return static_cast<uint8>(std::clamp(static_cast<int32>(std::floor(inRange / pageSize)) + static_cast<int32>(terrain::constants::MaxPages) / 2, 0, last));
		}

		/// @brief World coordinate of the border of a page towards smaller coordinates.
		float getPageStart(const uint8 page)
		{
			return static_cast<float>(static_cast<int32>(page) - static_cast<int32>(terrain::constants::MaxPages) / 2) * pageSize;
		}

		ReachingPlacement makePlacement(const uint64 uniqueId, const Vector3& origin, const AABB& worldBounds)
		{
			return { uniqueId, static_cast<uint16>((getPage(origin.x) << 8) | getPage(origin.z)), GetCoveredPages(origin, worldBounds) };
		}
	}

	PageRect GetCoveredPages(const Vector3& origin, const AABB& worldBounds)
	{
		PageRect pages{ getPage(origin.x), getPage(origin.z), getPage(origin.x), getPage(origin.z) };
		if (!worldBounds.IsNull())
		{
			pages.minX = std::min(pages.minX, getPage(worldBounds.min.x));
			pages.minZ = std::min(pages.minZ, getPage(worldBounds.min.z));
			pages.maxX = std::max(pages.maxX, getPage(worldBounds.max.x));
			pages.maxZ = std::max(pages.maxZ, getPage(worldBounds.max.z));
		}
		return pages;
	}

	float GetPageOverhang(const Vector3& origin, const AABB& worldBounds)
	{
		if (worldBounds.IsNull())
		{
			return 0.0f;
		}

		const float startX = getPageStart(getPage(origin.x));
		const float startZ = getPageStart(getPage(origin.z));
		return std::max({ 0.0f, startX - worldBounds.min.x, worldBounds.max.x - (startX + pageSize), startZ - worldBounds.min.z, worldBounds.max.z - (startZ + pageSize) });
	}

	uint64 GetPlacementIdFromFile(const String& file)
	{
		const size_t slash = file.find_last_of("/\\");
		const size_t begin = slash == String::npos ? 0 : slash + 1;
		const size_t dot = file.find('.', begin);
		const char* const first = file.data() + begin;
		const char* const last = file.data() + (dot == String::npos ? file.size() : dot);

		uint64 uniqueId = 0;
		const auto [end, result] = std::from_chars(first, last, uniqueId);
		return result == std::errc() && end == last ? uniqueId : 0;
	}

	String PlacementReachIndex::GetFileName(const String& worldDirectory)
	{
		return worldDirectory + "/Entities/Reach.wrch";
	}

	bool PlacementReachIndex::Read(io::Reader& reader)
	{
		m_placements.clear();

		uint32 magic = 0;
		uint32 size = 0;
		uint32 version = 0;
		uint32 count = 0;
		if (!(reader >> io::read<uint32>(magic) >> io::read<uint32>(size) >> io::read<uint32>(version) >> io::read<uint32>(count)) ||
			magic != *PlacementReachChunk || version != PlacementReachVersion)
		{
			return false;
		}

		for (uint32 i = 0; i < count; ++i)
		{
			ReachingPlacement placement;
			if (!(reader >> io::read<uint64>(placement.uniqueId) >> io::read<uint16>(placement.originPage)
				>> io::read<uint8>(placement.pages.minX) >> io::read<uint8>(placement.pages.minZ)
				>> io::read<uint8>(placement.pages.maxX) >> io::read<uint8>(placement.pages.maxZ)))
			{
				m_placements.clear();
				return false;
			}
			m_placements.emplace(placement.uniqueId, placement);
		}
		return true;
	}

	void PlacementReachIndex::Write(io::Writer& writer) const
	{
		ChunkWriter chunkWriter(PlacementReachChunk, writer);
		writer << io::write<uint32>(PlacementReachVersion) << io::write<uint32>(static_cast<uint32>(m_placements.size()));
		for (const auto& [uniqueId, placement] : m_placements)
		{
			writer << io::write<uint64>(uniqueId) << io::write<uint16>(placement.originPage)
				<< io::write<uint8>(placement.pages.minX) << io::write<uint8>(placement.pages.minZ)
				<< io::write<uint8>(placement.pages.maxX) << io::write<uint8>(placement.pages.maxZ);
		}
		chunkWriter.Finish();
	}

	bool PlacementReachIndex::Update(const uint64 uniqueId, const Vector3& origin, const AABB& worldBounds)
	{
		if (GetPageOverhang(origin, worldBounds) < MinimumPlacementOverhang)
		{
			return Remove(uniqueId);
		}

		const ReachingPlacement placement = makePlacement(uniqueId, origin, worldBounds);
		if (const ReachingPlacement* known = Find(uniqueId); known && *known == placement)
		{
			return false;
		}

		m_placements[uniqueId] = placement;
		return true;
	}

	bool PlacementReachIndex::Remove(const uint64 uniqueId)
	{
		return m_placements.erase(uniqueId) > 0;
	}

	bool PlacementReachIndex::Covers(const uint64 uniqueId, const Vector3& origin, const AABB& worldBounds) const
	{
		if (const ReachingPlacement* known = Find(uniqueId))
		{
			const ReachingPlacement placement = makePlacement(uniqueId, origin, worldBounds);
			return known->originPage == placement.originPage && known->pages.Contains(placement.pages);
		}
		return GetPageOverhang(origin, worldBounds) < MinimumPlacementOverhang;
	}

	const ReachingPlacement* PlacementReachIndex::Find(const uint64 uniqueId) const
	{
		const auto it = m_placements.find(uniqueId);
		return it != m_placements.end() ? &it->second : nullptr;
	}

	void ReachingPlacementStreaming::SetIndex(PlacementReachIndex index)
	{
		m_index = std::move(index);
		m_wanted.clear();
		for (const auto& [uniqueId, placement] : m_index.GetPlacements())
		{
			if (StandsOnLoadedPage(placement))
			{
				m_wanted.insert(uniqueId);
			}
		}
	}

	bool ReachingPlacementStreaming::IsReaching(const uint64 uniqueId, const uint16 page) const
	{
		const ReachingPlacement* placement = m_index.Find(uniqueId);
		return placement && placement->originPage == page;
	}

	std::vector<ReachingPlacement> ReachingPlacementStreaming::OnPageLoaded(const uint8 x, const uint8 z)
	{
		m_loadedPages.emplace(x, z);

		std::vector<ReachingPlacement> toLoad;
		for (const auto& [uniqueId, placement] : m_index.GetPlacements())
		{
			if (placement.pages.Contains(x, z) && m_wanted.insert(uniqueId).second)
			{
				toLoad.push_back(placement);
			}
		}
		return toLoad;
	}

	std::vector<uint64> ReachingPlacementStreaming::OnPageUnloaded(const uint8 x, const uint8 z)
	{
		m_loadedPages.erase({ x, z });

		std::vector<uint64> toUnload;
		for (const auto& [uniqueId, placement] : m_index.GetPlacements())
		{
			if (m_wanted.contains(uniqueId) && !StandsOnLoadedPage(placement))
			{
				m_wanted.erase(uniqueId);
				toUnload.push_back(uniqueId);
			}
		}
		return toUnload;
	}

	void ReachingPlacementStreaming::Clear()
	{
		m_loadedPages.clear();
		m_wanted.clear();
	}

	bool ReachingPlacementStreaming::StandsOnLoadedPage(const ReachingPlacement& placement) const
	{
		return std::any_of(m_loadedPages.begin(), m_loadedPages.end(), [&placement](const auto& page) { return placement.pages.Contains(page.first, page.second); });
	}
}

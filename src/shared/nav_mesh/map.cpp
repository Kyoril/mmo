
#include "map.h"

#include <DetourCommon.h>
#include <algorithm>
#include <cfloat>
#include <random>

#include "tile.h"
#include "instance_query_filter.h"

#include "memory_source.h"
#include "stream_source.h"
#include "reader.h"
#include "assets/asset_registry.h"
#include "log/default_log_levels.h"

#include "DetourNavMesh.h"

namespace mmo::nav
{
	static constexpr uint32 FileSignature = 'NAVM';
	static constexpr uint32 FileVersion = '0001';
	static constexpr uint32 FilePage = 'PAGE';
	static constexpr uint32 FileMap = 'MAP1';

	bool MapHeader::Verify(std::ostream& reason) const
	{
		if (sig != FileSignature)
		{
			reason << "file signature mismatch";
			return false;
		}

		if (ver != FileVersion)
		{
			reason << "file version mismatch";
			return false;
		}

		if (kind != FilePage)
		{
			reason << "unsupported file kind";
			return false;
		}

		return true;
	}

	Map::Map(const std::string& mapName)
		: m_mapName(mapName)
	{
		const String filename = mapName + ".map";

		// Every failure below leaves the map invalid, which means it has no navigation. Detour's query keeps a
		// null nav mesh until it is initialized, so a map that went on answering queries would crash the server.
		std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(filename);
		if (!file)
		{
			ELOG("Failed to open nav map " << filename << ", the map has no navigation");
			return;
		}

		io::StreamSource source{ *file };
		io::Reader reader{ source };

		uint32 magic;
		if (!(reader >> io::read<uint32>(magic)) || magic != FileMap)
		{
			ELOG("Nav map " << filename << " is not a nav map file, the map has no navigation");
			return;
		}

		// The flag says that a page bitmap follows. Until 2026-10 nav_builder wrote nothing after the magic for a
		// world without terrain, so a file that ends here is either one of those or was cut short.
		uint8 hasPages;
		if (!(reader >> io::read<uint8>(hasPages)))
		{
			ELOG("Nav map " << filename << " ends after its header (rebuild it with nav_builder), the map has no navigation");
			return;
		}

		if (!hasPages)
		{
			WLOG("Nav map " << filename << " has no navigation pages, the map has no navigation");
			return;
		}

		std::uint8_t pageBits[terrain::constants::MaxPages * terrain::constants::MaxPages / 8];
		if (reader.readPOD(pageBits); !reader)
		{
			ELOG("Nav map " << filename << " is truncated in its page bitmap, the map has no navigation");
			return;
		}

		// Extract bitmap
		size_t pageCount = 0;
		for (auto y = 0; y < terrain::constants::MaxPages; ++y)
		{
			for (auto x = 0; x < terrain::constants::MaxPages; ++x)
			{
				auto const offset = y * terrain::constants::MaxPages + x;
				auto const byte_offset = offset / 8;
				auto const bit_offset = offset % 8;

				m_hasPage[x][y] = (pageBits[byte_offset] & (1 << bit_offset)) != 0;
				if (m_hasPage[x][y])
				{
					++pageCount;
				}
			}
		}

		// Size the tile table for the whole map up front: rehashing it as pages arrive moves
		// every tile loaded so far, a multi-millisecond stall once a large map is half loaded.
		const size_t tileCount = pageCount * terrain::constants::TilesPerPage * terrain::constants::TilesPerPage;
		m_tiles.reserve(tileCount);

		dtNavMeshParams params;

		constexpr float mapOrigin = -32.f * terrain::constants::PageSize;

		params.orig[0] = mapOrigin;
		params.orig[1] = 0.f;
		params.orig[2] = mapOrigin;
		params.tileHeight = params.tileWidth = terrain::constants::TileSize;

		// Detour keeps about 100 bytes for every possible tile. Only the pages the map really has get
		// room (ReadPage rejects a page with more tiles than fit into one), at least one tile's worth
		// because Detour can not manage an empty table.
		params.maxTiles = static_cast<int>(std::max<size_t>(1, tileCount));
		params.maxPolys = 1 << DT_POLY_BITS;

		if (const dtStatus result = m_navMesh.init(&params); dtStatusFailed(result))
		{
			ELOG("Failed to initialize the navigation mesh of " << filename << ": " << result << ", the map has no navigation");
			return;
		}

		if (const dtStatus result = m_navQuery.init(&m_navMesh, 65535); dtStatusFailed(result))
		{
			ELOG("Failed to initialize the navigation mesh query of " << filename << ": " << result << ", the map has no navigation");
			return;
		}

		m_hasPages = true;
		m_valid = true;
	}

	bool Map::HasPage(const int32 x, const int32 y) const
	{
		ASSERT(x >= 0 && y >= 0);
		ASSERT(x < terrain::constants::MaxPages && y < terrain::constants::MaxPages);

		return m_hasPage[x][y];
	}

	bool Map::IsPageLoaded(const int32 x, const int32 y) const
	{
		ASSERT(x >= 0 && y >= 0);
		ASSERT(x < terrain::constants::MaxPages && y < terrain::constants::MaxPages);

		return m_loadedPage[x][y];
	}

	bool Map::LoadPage(int32 x, int32 y)
	{
		if (!m_valid)
		{
			return false;
		}

		if (IsPageLoaded(x, y))
		{
			return true;
		}

		if (!HasPage(x, y))
		{
			return false;
		}

		PageData page;
		if (!ReadPage(m_mapName, x, y, page))
		{
			return false;
		}

		return AddPage(std::move(page));
	}

	namespace
	{
		bool ReadPageFile(const std::string& mapName, const int32 x, const int32 y, PageData& out, std::ostream& reason)
		{
			std::stringstream strm;
			strm << std::setfill('0') << std::setw(2) << x << "_" << std::setfill('0') << std::setw(2) << y << ".nav";

			std::unique_ptr<std::istream> file = AssetRegistry::OpenFile(mapName + "/" + strm.str());
			if (!file)
			{
				reason << "file " << strm.str() << " not found";
				return false;
			}

			// Pull the whole page into memory with one read. Parsing straight from the stream costs
			// an istream call per byte of tile data, which made loading a large map take many seconds.
			file->seekg(0, std::ios::end);
			const std::streamoff fileSize = file->tellg();
			file->seekg(0, std::ios::beg);
			if (fileSize <= 0)
			{
				reason << "file is empty";
				return false;
			}

			std::vector<char> buffer(static_cast<size_t>(fileSize));
			if (!file->read(buffer.data(), static_cast<std::streamsize>(buffer.size())))
			{
				reason << "failed to read the file";
				return false;
			}

			io::MemorySource source{ buffer };
			io::Reader reader{ source };

			MapHeader header;
			if (reader.readPOD(header); !reader)
			{
				reason << "failed to read the page header";
				return false;
			}

			if (!header.Verify(reason))
			{
				return false;
			}

			if (header.x != static_cast<std::uint32_t>(x) ||
				header.y != static_cast<std::uint32_t>(y))
			{
				reason << "file references coordinates " << header.x << "x" << header.y << " instead";
				return false;
			}

			if (header.tileCount > terrain::constants::TilesPerPage * terrain::constants::TilesPerPage)
			{
				reason << "header claims " << header.tileCount << " tiles";
				return false;
			}

			out.x = x;
			out.y = y;
			out.tiles.clear();
			out.tiles.reserve(header.tileCount);

			for (auto i = 0u; i < header.tileCount; ++i)
			{
				PageData::TileData& tile = out.tiles.emplace_back();

				uint32 meshSize = 0;
				if (!(reader >> io::read<int32>(tile.x) >> io::read<int32>(tile.y) >> io::read<uint32>(meshSize)))
				{
					reason << "failed to read tile " << i;
					return false;
				}

				if (meshSize > source.getRest())
				{
					reason << "tile " << i << " claims " << meshSize << " bytes but only " << source.getRest() << " remain";
					return false;
				}

				tile.meshData.resize(meshSize);
				if (meshSize > 0)
				{
					source.read(reinterpret_cast<char*>(tile.meshData.data()), meshSize);
				}
			}

			return true;
		}
	}

	bool Map::ReadPage(const std::string& mapName, const int32 x, const int32 y, PageData& out, std::string* error)
	{
		std::ostringstream reason;
		if (ReadPageFile(mapName, x, y, out, reason))
		{
			return true;
		}

		if (error)
		{
			*error = reason.str();
		}
		else
		{
			ELOG("Failed to read nav page " << x << "x" << y << " of map " << mapName << ": " << reason.str());
		}

		return false;
	}

	bool Map::AddPage(PageData&& page)
	{
		const int32 x = page.x;
		const int32 y = page.y;

		// An invalid map never initialized its nav mesh, so Detour must not be handed tiles for it.
		if (!m_valid)
		{
			return false;
		}

		if (IsPageLoaded(x, y))
		{
			return true;
		}

		for (PageData::TileData& tileData : page.tiles)
		{
			// A malformed page repeating a tile would otherwise replace the installed Tile, whose
			// destructor pulls the valid Detour tile out of the mesh and leaves a hole.
			if (m_tiles.count({ tileData.x, tileData.y }) != 0)
			{
				WLOG("Nav page " << x << "x" << y << " of map " << m_mapName << " repeats tile " << tileData.x << "x" << tileData.y << ", ignoring the duplicate");
				continue;
			}

			auto tile = std::make_unique<Tile>(*this, tileData.x, tileData.y, std::move(tileData.meshData));
			m_tiles[{tile->GetX(), tile->GetY()}] = std::move(tile);
		}

		m_loadedPage[x][y] = true;

		return true;
	}

	void Map::UnloadPage(int32 x, int32 y)
	{
		if (!m_loadedPage[x][y])
			return;

		for (auto tileY = y * terrain::constants::TilesPerPage;
			tileY < (y + 1) * terrain::constants::TilesPerPage; ++tileY)
		{
			for (auto tileX = x * terrain::constants::TilesPerPage;
				tileX < (x + 1) * terrain::constants::TilesPerPage; ++tileX)
			{
				auto i = m_tiles.find({ tileX, tileY });

				if (i != m_tiles.end())
				{
					m_tiles.erase(i);
				}
			}
		}

		m_loadedPage[x][y] = false;
	}

	int32 Map::LoadAllPages()
	{
		int32 result = 0;

		for (auto y = 0; y < terrain::constants::MaxPages; ++y)
		{
			for (auto x = 0; x < terrain::constants::MaxPages; ++x)
			{
				if (LoadPage(x, y))
				{
					++result;
				}
			}
		}

		return result;
	}

	void Map::UnloadAllPages()
	{
		for (auto y = 0; y < terrain::constants::MaxPages; ++y)
		{
			for (auto x = 0; x < terrain::constants::MaxPages; ++x)
			{
				m_loadedPage[x][y] = false;
			}
		}

		m_tiles.clear();
	}


	bool Map::FindPath(const Vector3& start, const Vector3& end, std::vector<Vector3>& output, bool allowPartial, const dtQueryFilter* filter, const float verticalSearchExtent) const
	{
		if (!m_valid)
		{
			return false;
		}

		const dtQueryFilter* queryFilter = filter ? filter : &m_queryFilter;

		const float extents[] = { 5.f, verticalSearchExtent, 5.f };

		float recastStart[3] = { start.x, start.y, start.z };
		float recastEnd[3] = { end.x, end.y, end.z };

		dtPolyRef startPolyRef, endPolyRef;
		if (!dtStatusSucceed(m_navQuery.findNearestPoly(recastStart, extents, queryFilter,
			&startPolyRef, nullptr)))
		{
			return false;
		}

		if (!startPolyRef)
		{
			return false;
		}

		if (!dtStatusSucceed(m_navQuery.findNearestPoly(recastEnd, extents, queryFilter,
			&endPolyRef, nullptr)))
		{
			return false;
		}

		if (!endPolyRef)
		{
			return false;
		}

		// Just build a shortcut path?
		if (startPolyRef == endPolyRef)
		{
			// An end position outside the poly resolved to it as the nearest open poly. This is
			// the case for a target standing on a poly the filter rejects, so clamp it onto the
			// poly instead of walking into the rejected one.
			float closest[3];
			bool overPoly = false;
			Vector3 shortcutEnd = end;
			if (dtStatusSucceed(m_navQuery.closestPointOnPoly(endPolyRef, recastEnd, closest, &overPoly)) && !overPoly)
			{
				shortcutEnd = Vector3(closest[0], closest[1], closest[2]);
			}

			output.push_back(start);
			output.push_back(shortcutEnd);
			return true;
		}

		// Clamp the requested start/end onto the nav mesh so the corridor and the funnel use
		// positions that actually lie on a polygon.
		float startNearest[3], endNearest[3];
		m_navQuery.closestPointOnPoly(startPolyRef, recastStart, startNearest, nullptr);
		m_navQuery.closestPointOnPoly(endPolyRef, recastEnd, endNearest, nullptr);

		dtPolyRef polys[MaxPathPolys];
		int npolys = 0;

		if (!dtStatusSucceed(m_navQuery.findPath(startPolyRef, endPolyRef, startNearest, endNearest, queryFilter, polys, &npolys, MaxPathPolys)) || npolys == 0)
		{
			return false;
		}

		// If the corridor does not actually end on the requested polygon, the destination could
		// not be reached. For a partial path we clamp the target to the closest point on the last
		// reachable polygon; otherwise we report failure.
		float targetPos[3];
		dtVcopy(targetPos, endNearest);
		if (polys[npolys - 1] != endPolyRef)
		{
			if (!allowPartial)
			{
				return false;
			}

			m_navQuery.closestPointOnPoly(polys[npolys - 1], endNearest, targetPos, nullptr);
		}

		// String-pull the polygon corridor into a straight-line waypoint list (the funnel
		// algorithm). This yields the optimal corner-to-corner route instead of a path that
		// slides along polygon/obstacle edges, which is what made units veer towards nearby
		// trees and fences before continuing on.
		float straightPath[MaxPathPolys * 3];
		unsigned char straightPathFlags[MaxPathPolys];
		dtPolyRef straightPathPolys[MaxPathPolys];
		int straightPathCount = 0;

		if (!dtStatusSucceed(m_navQuery.findStraightPath(startNearest, targetPos, polys, npolys,
			straightPath, straightPathFlags, straightPathPolys, &straightPathCount, MaxPathPolys, 0)) || straightPathCount < 1)
		{
			return false;
		}

		// The polygons of the corridor between two corners: the polygon of a corner is the one entered
		// there, the end of the path has none.
		const auto cornerPoly = [&](const int corner, const int firstPoly)
		{
			const dtPolyRef* const found = std::find(polys + firstPoly, polys + npolys, straightPathPolys[corner]);
			return found == polys + npolys ? npolys - 1 : static_cast<int>(found - polys);
		};

		// Take the height of a waypoint from the corridor, so densified waypoints follow terrain height
		// instead of cutting straight through hills between distant corners. Only the polygons of the
		// segment count: the nearest polygon of the whole mesh can be the ground under a floor or a
		// stair, which would lead the unit through the floor.
		const auto sampleHeight = [&](const Vector3& point, const int firstPoly, const int lastPoly) -> Vector3
		{
			const float pos[3] = { point.x, point.y, point.z };

			float height = point.y;
			float nearestDistanceSq = FLT_MAX;
			for (int i = firstPoly; i <= lastPoly; ++i)
			{
				float closest[3];
				bool overPoly = false;
				if (dtStatusFailed(m_navQuery.closestPointOnPoly(polys[i], pos, closest, &overPoly)))
				{
					continue;
				}

				// A point on an edge can miss the polygons on both sides by a rounding error, so the
				// polygon closest in plan is used then.
				const float distanceSq = overPoly ? 0.0f : dtVdist2DSqr(pos, closest);
				if (distanceSq < nearestDistanceSq)
				{
					nearestDistanceSq = distanceSq;
					height = closest[1];
				}

				if (overPoly)
				{
					break;
				}
			}

			return Vector3(point.x, height, point.z);
		};

		// Subdivide long straight segments so the unit hugs the ground over uneven terrain.
		// The inserted points lie exactly on the straight funnel line, so this does not
		// reintroduce any detours - it only corrects height.
		constexpr float kStepSize = 3.0f;

		output.clear();
		output.reserve(static_cast<size_t>(straightPathCount) * 2);

		Vector3 previous(straightPath[0], straightPath[1], straightPath[2]);
		output.push_back(sampleHeight(previous, 0, 0));

		int firstPoly = 0;
		for (int i = 1; i < straightPathCount; ++i)
		{
			const Vector3 corner(straightPath[i * 3], straightPath[i * 3 + 1], straightPath[i * 3 + 2]);

			const int lastPoly = cornerPoly(i, firstPoly);

			const Vector3 segment = corner - previous;
			const float segmentLength = segment.GetLength();

			if (segmentLength > kStepSize)
			{
				const int steps = static_cast<int>(segmentLength / kStepSize);
				for (int s = 1; s < steps; ++s)
				{
					const Vector3 interpolated = previous + segment * (static_cast<float>(s) * kStepSize / segmentLength);
					output.push_back(sampleHeight(interpolated, firstPoly, lastPoly));
				}
			}

			output.push_back(sampleHeight(corner, firstPoly, lastPoly));
			previous = corner;
			firstPoly = lastPoly;
		}

		return true;
	}

	namespace {

		float random_between_0_and_1() {
			std::random_device rd;
			std::mt19937 gen(rd());
			std::uniform_real_distribution<> dis(0.0, 1.0);

			return static_cast<float>(dis(gen));
		}

	} // anonymous namespace

	bool Map::FindRandomPointAroundCircle(const Vector3& centerPosition, float radius, Vector3& randomPoint, const dtQueryFilter* filter) const
	{
		if (!m_valid)
		{
			return false;
		}

		const dtQueryFilter* queryFilter = filter ? filter : &m_queryFilter;

		constexpr int maxAttempts = 10;

		// Prepare for Recast/Detour calls.
		const float recastCenter[3] = { centerPosition.x, centerPosition.y, centerPosition.z };
		constexpr float extents[] = { 1.f, 2.f, 1.f };

		// Find the nearest polygon to centerPosition.
		dtPolyRef startRef;
		if (!dtStatusSucceed(m_navQuery.findNearestPoly(recastCenter, extents, queryFilter, &startRef, nullptr)))
			return false;

		// Try multiple times to get a point that is truly within 'radius'.
		for (int i = 0; i < maxAttempts; ++i)
		{
			float outputPoint[3];
			dtPolyRef randomRef;

			// Ask Recast for a random point around the circle.
			if (dtStatusSucceed(m_navQuery.findRandomPointAroundCircle(
				startRef,
				recastCenter,
				radius,
				queryFilter,
				&random_between_0_and_1,  // your custom frand() or similar
				&randomRef,
				outputPoint)))
			{
				// Check if Detour's picked point is actually within the circle.
				const float dx = outputPoint[0] - centerPosition.x;
				const float dy = outputPoint[1] - centerPosition.y;
				const float dz = outputPoint[2] - centerPosition.z;

				if ((dx * dx + dy * dy + dz * dz) <= (radius * radius))
				{
					// Good point!
					randomPoint = Vector3(outputPoint[0], outputPoint[1], outputPoint[2]);
					return true;
				}
			}
		}

		// We could not find a valid point that satisfies the distance constraint.
		return false;
	}

	bool Map::LineOfSight(const Vector3& start, const Vector3& end, const dtQueryFilter* filter) const
	{
		Vector3 unused;
		return LineOfSightEx(start, end, unused, filter);
	}

	bool Map::LineOfSightEx(const Vector3& start, const Vector3& end, Vector3& hitPoint, const dtQueryFilter* filter) const
	{
		hitPoint = end;

		// Without a nav mesh nothing is known to block the ray, the same answer as for a start off the mesh.
		if (!m_valid)
		{
			return true;
		}

		const dtQueryFilter* queryFilter = filter ? filter : &m_queryFilter;

		// Trivially clear when positions are identical.
		const float dx = end.x - start.x;
		const float dz = end.z - start.z;
		const float dy = end.y - start.y;
		if (dx * dx + dz * dz + dy * dy < 0.0001f)
		{
			return true;
		}

		// NOTE: This raycast operates on the Detour navigation mesh polygon graph.
		// It detects LOS blockage only where the ray crosses a non-traversable
		// polygon boundary (i.e. a gap in the walkable surface). It does NOT model
		// walls, pillars, or any geometry that doesn't create a gap in the nav mesh.
		// For accurate interior/wall LOS a separate collision mesh is required.
		const float startPos[3] = { start.x, start.y, start.z };
		const float endPos[3]   = { end.x,   end.y,   end.z   };

		constexpr float extents[] = { 2.f, 4.f, 2.f };

		dtPolyRef startRef;
		if (!dtStatusSucceed(m_navQuery.findNearestPoly(startPos, extents, queryFilter, &startRef, nullptr)) || !startRef)
		{
			// Can't locate start on nav mesh — assume clear.
			return true;
		}

		float hitT = 0.f;
		float hitNormal[3] = {};
		dtPolyRef polys[MaxPathPolys];
		int npolys = 0;

		const dtStatus status = m_navQuery.raycast(
			startRef, startPos, endPos, queryFilter,
			&hitT, hitNormal, polys, &npolys, MaxPathPolys);

		if (dtStatusFailed(status))
		{
			return true;
		}

		if (hitT < 1.0f)
		{
			// Ray was blocked; compute the exact hit position.
			hitPoint.x = startPos[0] + hitT * (endPos[0] - startPos[0]);
			hitPoint.y = startPos[1] + hitT * (endPos[1] - startPos[1]);
			hitPoint.z = startPos[2] + hitT * (endPos[2] - startPos[2]);
			return false;
		}

		return true;
	}

	const Tile* Map::GetTile(float x, float y) const
	{
		// find the tile corresponding to this (x, y)
		int tileX, tileY;

		// maps based on a global WMO have their tiles positioned differently
		if (HasPages())
		{
			TODO("Implement coordinate calculation");
			//WorldToTile({ x, y, 0.f }, tileX, tileY);
		}
		else
		{
			TODO("Implement coordinate calculation");
		}

		auto const tile = m_tiles.find({ tileX, tileY });

		return tile == m_tiles.end() ? nullptr : tile->second.get();
	}

	std::vector<dtPolyRef> Map::FindDoorPolys(const DoorVolume& volume) const
	{
		std::vector<dtPolyRef> result;
		if (!m_valid)
		{
			return result;
		}

		Vector3 min, max;
		volume.GetWorldBounds(min, max);
		const float center[3] = { (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f };
		const float halfExtents[3] = { (max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f };

		dtQueryFilter doorsOnly;
		doorsOnly.setIncludeFlags(DoorPolyFlag);

		dtPolyRef polys[MaxStackedPolys];
		int polyCount = 0;
		if (dtStatusFailed(m_navQuery.queryPolygons(center, halfExtents, &doorsOnly, polys, &polyCount, MaxStackedPolys)))
		{
			return result;
		}

		for (int i = 0; i < polyCount; ++i)
		{
			const dtMeshTile* tile = nullptr;
			const dtPoly* poly = nullptr;
			if (dtStatusFailed(m_navMesh.getTileAndPolyByRef(polys[i], &tile, &poly)) || poly->vertCount == 0)
			{
				continue;
			}

			Vector3 polyCenter = Vector3::Zero;
			for (unsigned char v = 0; v < poly->vertCount; ++v)
			{
				const float* vert = &tile->verts[poly->verts[v] * 3];
				polyCenter += Vector3(vert[0], vert[1], vert[2]);
			}
			polyCenter /= static_cast<float>(poly->vertCount);

			// The box overlap above also catches door polys of a neighbouring door; the strip a
			// door's own volume carved has its center inside that volume.
			if (volume.ContainsXZ(polyCenter))
			{
				result.push_back(polys[i]);
			}
		}

		return result;
	}

	namespace
	{
		/// Whether a convex nav poly reaches into a door's own footprint: an oriented XZ rectangle
		/// around the volume's center with half extents halfX/halfZ (separating axis test), within
		/// the volume's Y range. A poly that only touches the footprint's edge does not count.
		bool PolyEntersFootprint(const dtMeshTile& tile, const dtPoly& poly, const DoorVolume& volume, const float halfX, const float halfZ)
		{
			constexpr float epsilon = 0.01f;

			float pointsX[DT_VERTS_PER_POLYGON];
			float pointsZ[DT_VERTS_PER_POLYGON];
			float minY = FLT_MAX;
			float maxY = -FLT_MAX;
			const int count = poly.vertCount;
			for (int v = 0; v < count; ++v)
			{
				const float* vert = &tile.verts[poly.verts[v] * 3];
				pointsX[v] = vert[0] - volume.center.x;
				pointsZ[v] = vert[2] - volume.center.z;
				minY = std::min(minY, vert[1]);
				maxY = std::max(maxY, vert[1]);
			}

			if (minY > volume.maxY || maxY < volume.minY)
			{
				return false;
			}

			const auto project = [&](const float axisX, const float axisZ, float& outMin, float& outMax)
			{
				outMin = FLT_MAX;
				outMax = -FLT_MAX;
				for (int v = 0; v < count; ++v)
				{
					const float d = pointsX[v] * axisX + pointsZ[v] * axisZ;
					outMin = std::min(outMin, d);
					outMax = std::max(outMax, d);
				}
			};

			// The footprint's own axes: the poly must overlap it by more than epsilon, so a floor
			// ending at a zero-thickness door plane does not count as running through it.
			float polyMin, polyMax;
			project(volume.axisX.x, volume.axisX.z, polyMin, polyMax);
			if (polyMax <= -halfX + epsilon || polyMin >= halfX - epsilon)
			{
				return false;
			}

			project(volume.axisZ.x, volume.axisZ.z, polyMin, polyMax);
			if (polyMax <= -halfZ + epsilon || polyMin >= halfZ - epsilon)
			{
				return false;
			}

			// The poly's edge normals.
			for (int v = 0; v < count; ++v)
			{
				const int next = (v + 1) % count;
				const float normalX = -(pointsZ[next] - pointsZ[v]);
				const float normalZ = pointsX[next] - pointsX[v];
				project(normalX, normalZ, polyMin, polyMax);

				const float boxExtent =
					halfX * std::abs(volume.axisX.x * normalX + volume.axisX.z * normalZ) +
					halfZ * std::abs(volume.axisZ.x * normalX + volume.axisZ.z * normalZ);
				if (boxExtent <= polyMin || -boxExtent >= polyMax)
				{
					return false;
				}
			}

			return true;
		}
	}

	bool Map::HasPolysIn(const DoorVolume& volume) const
	{
		if (!m_valid)
		{
			return false;
		}

		Vector3 min, max;
		volume.GetWorldBounds(min, max);
		const float center[3] = { (min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f, (min.z + max.z) * 0.5f };
		const float halfExtents[3] = { (max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f };

		dtPolyRef polys[MaxStackedPolys];
		int polyCount = 0;
		if (dtStatusFailed(m_navQuery.queryPolygons(center, halfExtents, &m_queryFilter, polys, &polyCount, MaxStackedPolys)))
		{
			return false;
		}

		// queryPolygons only tests coarse bounds, and the volume is grown by DoorVolumeInflate on
		// each side: the floor in front of a door set into a wall ends inside that margin without
		// passing the door. Only a poly reaching into the door's own footprint is a way through.
		const float footprintHalfX = std::max(0.f, volume.halfX - DoorVolumeInflate);
		const float footprintHalfZ = std::max(0.f, volume.halfZ - DoorVolumeInflate);
		for (int i = 0; i < polyCount; ++i)
		{
			const dtMeshTile* tile = nullptr;
			const dtPoly* poly = nullptr;
			if (dtStatusFailed(m_navMesh.getTileAndPolyByRef(polys[i], &tile, &poly)) || poly->vertCount == 0)
			{
				continue;
			}

			if (PolyEntersFootprint(*tile, *poly, volume, footprintHalfX, footprintHalfZ))
			{
				return true;
			}
		}

		return false;
	}
}

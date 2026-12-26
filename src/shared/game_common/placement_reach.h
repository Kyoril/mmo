// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/aabb.h"
#include "math/vector3.h"

#include <map>
#include <set>
#include <vector>

namespace io
{
	class Reader;
	class Writer;
}

namespace mmo
{
	/// A placement is stored with the terrain page its origin lies in, and pages are loaded around the player. A
	/// building that reaches this many meters or more over the border of its page is listed in the world's
	/// PlacementReachIndex and stays loaded with every page it stands on. Any other one is at least a page size less
	/// this distance away when it goes.
	constexpr float MinimumPlacementOverhang = 50.0f;

	/// @brief A rectangle of terrain pages, borders included.
	struct PageRect
	{
		uint8 minX = 0;
		uint8 minZ = 0;
		uint8 maxX = 0;
		uint8 maxZ = 0;

		/// @brief Whether a page lies in the rectangle.
		[[nodiscard]] bool Contains(const uint8 x, const uint8 z) const { return x >= minX && x <= maxX && z >= minZ && z <= maxZ; }

		/// @brief Whether another rectangle lies in this one completely.
		[[nodiscard]] bool Contains(const PageRect& other) const { return Contains(other.minX, other.minZ) && Contains(other.maxX, other.maxZ); }

		bool operator==(const PageRect& other) const = default;
	};

	/// @brief Gets the pages a placement stands on: those its bounds touch, and the one its origin lies in.
	/// @param origin Position of the placement.
	/// @param worldBounds World-space bounds of the placement, child world models included. A null box covers nothing.
	[[nodiscard]] PageRect GetCoveredPages(const Vector3& origin, const AABB& worldBounds);

	/// @brief Gets how far a placement reaches over the border of the page its origin lies in, in meters (0 or more).
	[[nodiscard]] float GetPageOverhang(const Vector3& origin, const AABB& worldBounds);

	/// @brief Gets the unique id of a placement from the path of its file (".../Entities/<page>/<id>.wobj"), 0 if it has none.
	[[nodiscard]] uint64 GetPlacementIdFromFile(const String& file);

	/// @brief A placement that stands on more pages than the one its file belongs to.
	struct ReachingPlacement
	{
		uint64 uniqueId = 0;

		/// Index of the page its file is stored with (x in the high byte, z in the low byte).
		uint16 originPage = 0;

		/// The pages it stands on.
		PageRect pages;

		bool operator==(const ReachingPlacement& other) const = default;
	};

	/// @brief The placements of a world that reach far over the border of their page.
	/// @details Whether a building stands on a page cannot be told before its own page is loaded, which may be too late.
	///          The world editor writes this list when it saves a world and with --bake-placement-reach; a test compares it
	///          with the world (tools/tests/test_placement_reach.py).
	class PlacementReachIndex final
	{
	public:
		/// @brief Gets the path of a world's index.
		/// @param worldDirectory The directory of the world's pages, e.g. "Worlds/Development/Development".
		[[nodiscard]] static String GetFileName(const String& worldDirectory);

		/// @brief Reads the index, replacing what was in it. Nothing is in it after a failure.
		/// @return False if the data is no index this version can read.
		bool Read(io::Reader& reader);

		/// @brief Writes the index. The same content always gives the same bytes.
		void Write(io::Writer& writer) const;

		/// @brief Enters a placement, or takes it out if it does not reach far enough.
		/// @return Whether the index changed.
		bool Update(uint64 uniqueId, const Vector3& origin, const AABB& worldBounds);

		/// @brief Takes a placement out.
		/// @return Whether the index changed.
		bool Remove(uint64 uniqueId);

		/// @brief Whether the index says what it has to about a placement, i.e. whether it is up to date.
		[[nodiscard]] bool Covers(uint64 uniqueId, const Vector3& origin, const AABB& worldBounds) const;

		/// @brief Finds a placement, nullptr if it is not in the index.
		[[nodiscard]] const ReachingPlacement* Find(uint64 uniqueId) const;

		/// @brief The placements by their unique id.
		[[nodiscard]] const std::map<uint64, ReachingPlacement>& GetPlacements() const { return m_placements; }

	private:
		std::map<uint64, ReachingPlacement> m_placements;
	};

	/// @brief Decides when the placements of a PlacementReachIndex are loaded and unloaded: they are wanted as long as one
	///        of the pages they stand on is loaded.
	class ReachingPlacementStreaming final
	{
	public:
		/// @brief Sets the index. Pages that are loaded already count for it.
		void SetIndex(PlacementReachIndex index);

		[[nodiscard]] const PlacementReachIndex& GetIndex() const { return m_index; }

		/// @brief Whether the index decides about a placement, instead of the page it is stored with.
		/// @param page Index of the page the placement is stored with. If the index names another one it is out of date, and
		///        the placement has to come and go with its page: the index does not know where its file is.
		[[nodiscard]] bool IsReaching(uint64 uniqueId, uint16 page) const;

		/// @brief Whether a placement of the index has to be there with the pages loaded now.
		[[nodiscard]] bool IsWanted(const uint64 uniqueId) const { return m_wanted.contains(uniqueId); }

		/// @brief Notes that a page was loaded.
		/// @return The placements to load now. One that is there with another page already is not among them.
		std::vector<ReachingPlacement> OnPageLoaded(uint8 x, uint8 z);

		/// @brief Notes that a page was unloaded.
		/// @return Unique ids of the placements to unload now: no page they stand on is loaded any more.
		std::vector<uint64> OnPageUnloaded(uint8 x, uint8 z);

		/// @brief Forgets the loaded pages, for when everything was unloaded.
		void Clear();

	private:
		/// @brief Whether a page the placement stands on is loaded.
		[[nodiscard]] bool StandsOnLoadedPage(const ReachingPlacement& placement) const;

	private:
		PlacementReachIndex m_index;

		/// Loaded pages as (x, z).
		std::set<std::pair<uint8, uint8>> m_loadedPages;

		std::set<uint64> m_wanted;
	};
}

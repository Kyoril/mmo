// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace mmo
{
	namespace nav
	{
		class Map;
		class PageStreamer;
	}

	class ServerCollisionMap;
	class ServerWaterMap;

	/// @brief What a map is loaded from thousands of files for: static collision geometry and water.
	struct MapGeometry
	{
		std::shared_ptr<const ServerCollisionMap> collision;

		/// Null when the map has no water.
		std::unique_ptr<ServerWaterMap> water;

		MapGeometry();
		MapGeometry(MapGeometry&& other) noexcept;
		MapGeometry& operator=(MapGeometry&& other) noexcept;
		~MapGeometry();

		/// @brief Loads the geometry of a map. Takes seconds on a large one, may run on any thread.
		/// @param directory The map directory (proto::MapEntry::directory()).
		/// @param stop Ends the loading early once it is true, the result is of no use then. May be null.
		[[nodiscard]] static MapGeometry Load(const std::string& directory, const std::atomic<bool>* stop = nullptr);
	};

	/// @brief The read-only data of one map, loaded once and shared by every world instance of it:
	/// nav mesh (streamed in), static collision geometry and water.
	/// @details Per-instance state (door collision, the nav query filter) lives in NavMapData.
	/// World thread only: Detour is not thread safe and the world server runs single threaded.
	class MapStaticData final : public NonCopyable
	{
	public:
		/// @brief Loads the map's collision and water data and starts streaming its nav mesh.
		/// @param directory The map directory (proto::MapEntry::directory()).
		explicit MapStaticData(const std::string& directory);

		/// @brief Takes over geometry that is loaded already and starts streaming the nav mesh.
		MapStaticData(const std::string& directory, MapGeometry geometry);
		~MapStaticData() override;

	public:
		/// @brief The map directory this data was loaded from.
		[[nodiscard]] const std::string& GetDirectory() const { return m_directory; }

		/// @brief The shared nav mesh. Pages may still be streaming in, see EnsureNavLoaded.
		[[nodiscard]] nav::Map& GetNavMap() { return *m_navMap; }

		/// @copydoc GetNavMap
		[[nodiscard]] const nav::Map& GetNavMap() const { return *m_navMap; }

		/// @brief Installs every nav page overlapping the XZ rectangle. No-op once streaming is complete.
		void EnsureNavLoaded(float minX, float minZ, float maxX, float maxZ);

		/// @brief Whether nav pages are still streaming in.
		[[nodiscard]] bool IsNavStreaming() const { return m_pageStreamer != nullptr; }

		/// @brief Installs streamed nav pages within a time budget. Called once per world tick.
		void Update();

		/// @brief Static collision geometry, for per-instance ServerCollisionMap views.
		[[nodiscard]] std::shared_ptr<const ServerCollisionMap> GetStaticCollision() const { return m_geometry.collision; }

		/// @brief Water data, or null when the map has no water.
		[[nodiscard]] const ServerWaterMap* GetWaterMap() const { return m_geometry.water.get(); }

		/// @brief Records that a door entry was reported for having no door polys in this map's
		/// nav mesh, so the report appears once per door entry and map, not once per instance.
		/// @return True the first time for an entry.
		bool MarkDoorWithoutNavPolysReported(uint32 entry) { return m_doorsWithoutNavPolysReported.insert(entry).second; }

	private:
		const std::string m_directory;
		std::unique_ptr<nav::Map> m_navMap;
		/// Declared after m_navMap, which it fills, so it is destroyed first. Reset once complete.
		std::unique_ptr<nav::PageStreamer> m_pageStreamer;
		std::chrono::steady_clock::time_point m_navStreamStart;
		const MapGeometry m_geometry;
		/// Door entries already reported by MarkDoorWithoutNavPolysReported.
		std::unordered_set<uint32> m_doorsWithoutNavPolysReported;
	};

	/// @brief Hands out one MapStaticData per map directory, shared by all instances of that map.
	/// @details Holds only weak references: the data is freed when the last instance using it is
	/// destroyed, and loaded again by the next Acquire. A reset dungeon (destroyed and recreated)
	/// therefore reloads its data unless another instance of the same map is still alive.
	///
	/// Prepare loads the geometry of a map on a thread of its own, so that the world keeps running
	/// meanwhile. What it loaded is kept until the first Acquire.
	/// World thread only.
	class MapStaticDataRegistry final : public NonCopyable
	{
	public:
		MapStaticDataRegistry();
		~MapStaticDataRegistry() override;

	public:
		/// @brief Starts loading a map in the background, unless its data is alive, loaded or on its way.
		void Prepare(const std::string& directory);

		/// @brief Whether Acquire returns without having to load or wait.
		[[nodiscard]] bool IsReady(const std::string& directory) const;

		/// @brief Returns the live data of a map. Loads it if no instance holds it and nobody
		/// prepared it, and waits for the end of a running preparation.
		[[nodiscard]] std::shared_ptr<MapStaticData> Acquire(const std::string& directory);

		/// @brief Updates every live map's data once (nav page streaming) and forgets freed maps.
		void Update();

		/// @brief Number of maps whose data is currently alive.
		[[nodiscard]] size_t GetLiveCount();

	private:
		class Preparation;

		void Prune();

	private:
		std::unordered_map<std::string, std::unique_ptr<Preparation>> m_preparations;
		std::unordered_map<std::string, std::weak_ptr<MapStaticData>> m_maps;
	};
}

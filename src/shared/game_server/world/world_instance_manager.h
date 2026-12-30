// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "world_instance.h"
#include "map_static_data.h"
#include "heap_release_timer.h"
#include "tick_statistics.h"
#include "game/game.h"

#include "asio.hpp"

#include <functional>
#include <memory>
#include <vector>
#include <mutex>
#include <map>

#include "game_server/trigger_handler.h"
#include "base/signal.h"

namespace mmo
{
	class Universe;
	class RegularUpdate;
	class TimerQueue;

	/// Manages active world instances.
	class WorldInstanceManager : public NonCopyable
	{
	public:
		/// Fired whenever a world instance has been created.
		signal<void(InstanceId)> instanceCreated;

		/// Fired whenever a world instance has been destroyed.
		signal<void(InstanceId)> instanceDestroyed;

	public:
		/// Creates a new instance of the WorldInstanceManager class and initializes it.
		///	@param ioContext The global async io context to use.
		explicit WorldInstanceManager(asio::io_context& ioContext,
			Universe& universe, const proto::Project& project,
			IdGenerator<uint64>& objectIdGenerator, ITriggerHandler& triggerHandler, const ConditionMgr& conditionMgr);

	public:
		/// Gets the registry of per-map static data shared by all instances of a map.
		MapStaticDataRegistry& GetMapStaticData() { return m_mapStaticData; }

		/// Creates a new world instance using a specific map id.
		/// @param mapId The map id that is hosted.
		WorldInstance& CreateInstance(MapId mapId);

		/// Creates a new world instance under an id chosen by the realm.
		/// @param mapId The map id that is hosted.
		/// @param instanceId The id of the new instance.
		/// @returns nullptr if the id is nil or already in use or if the map does not exist.
		WorldInstance* CreateInstanceWithId(MapId mapId, InstanceId instanceId);

		/// Starts loading what the instances of a map share, in the background. The first instance is there at once then.
		void PrepareMap(MapId mapId);

		/// Creates a new world instance under an id chosen by the realm, once the data of its map is loaded. That happens
		/// in the background, the world keeps running meanwhile.
		/// @param mapId The map id that is hosted.
		/// @param instanceId The id of the new instance.
		/// @param done Called with whether the instance exists now, at once if there is nothing to wait for. Not called
		///		if the order is withdrawn.
		void CreateInstanceWhenLoaded(MapId mapId, InstanceId instanceId, std::function<void(bool created)> done);

		/// Withdraws an order of CreateInstanceWhenLoaded that still waits.
		/// @returns false if there is none for this id.
		bool WithdrawInstance(InstanceId instanceId);

		/// Withdraws all orders of CreateInstanceWhenLoaded that still wait.
		void WithdrawAllInstances();

		/// Tries to restore the instance.
		WorldInstance& LoadInstance(InstanceId instanceId);

		/// Gets a world instance by it's id.
		WorldInstance* GetInstanceById(InstanceId instanceId);

		/// Calls a function for every instance.
		void ForEachInstance(const std::function<void(WorldInstance& instance)>& callback) const;

		/// Destroys a world instance by its id. Fires the instanceDestroyed signal.
		/// @param instanceId The id of the instance to destroy.
		void DestroyInstance(InstanceId instanceId);

		/// Destroys every world instance. Fires the instanceDestroyed signal for each of them.
		/// Must not be called from inside a world update.
		void DestroyAllInstances();

		/// Sets the game time of day of every hosted instance and of every instance created later.
		///
		/// The realm is the authority on the time of day; this is called whenever it tells this
		/// world node what time it is. The time is kept as an offset to this machine's system time
		/// of day, so it keeps running on its own afterwards.
		/// @param timeOfDay Time of day in milliseconds since midnight.
		/// @param transitionMs How long clients should blend towards the new time, 0 = instantly.
		void SetTimeOfDay(GameTime timeOfDay, uint32 transitionMs);

		/// Gets the current game time of day in milliseconds since midnight. Until the realm sends
		/// a time of day, this is the system time of day.
		[[nodiscard]] GameTime GetTimeOfDay() const;

		/// Stops the world update tick.
		///
		/// The tick re-arms itself every 30ms, so it is permanently outstanding io_context work.
		/// A shutdown that waits for the context to drain never finishes while it is running --
		/// this is what ends it.
		void Stop();

	private:
		/// Creates an instance. A nil id is replaced by a random one.
		WorldInstance& AddInstance(MapId mapId, InstanceId instanceId);

		void OnUpdate();

		void Update(const RegularUpdate& update);

		/// Creates the ordered instances whose map is loaded by now.
		void CreateOrderedInstances();

		/// Checks for empty dungeon instances and destroys them after the timeout.
		void CheckEmptyDungeonInstances();

		void ScheduleNextUpdate();

	private:
		Universe& m_universe;
		const proto::Project& m_project;
		IdGenerator<uint64>& m_objectIdGenerator;
		const ConditionMgr& m_conditionMgr;

		typedef std::vector<std::unique_ptr<WorldInstance>> WorldInstances;
		asio::high_resolution_timer m_updateTimer;

		/// Set by Stop(). Keeps ScheduleNextUpdate from re-arming the tick during shutdown.
		bool m_stopped = false;

		/// Per-map nav mesh, static collision and water, shared by every instance of a map.
		/// Declared before m_worldInstances so it is destroyed after the instances.
		MapStaticDataRegistry m_mapStaticData;

		WorldInstances m_worldInstances;

		/// An instance that waits for the data of its map.
		struct InstanceOrder
		{
			MapId mapId;
			InstanceId instanceId;
			std::function<void(bool)> done;
		};

		std::vector<InstanceOrder> m_instanceOrders;

		GameTime m_lastTick;

		/// When the memory of closed instances is given back to the system.
		HeapReleaseTimer m_heapRelease;

		/// How long the updates of all instances take, logged once a minute.
		TickStatistics m_tickStatistics;

		std::mutex m_worldInstanceMutex;

		ITriggerHandler& m_triggerHandler;

		/// Offset from this machine's system time of day to the game time of day, in [0, one day).
		GameTime m_timeOfDayOffset = 0;

		/// Tracks when dungeon instances became empty (instanceId -> timestamp).
		std::map<InstanceId, GameTime> m_emptyDungeonTimestamps;

		/// How long an empty dungeon instance survives before being destroyed (in milliseconds).
		static constexpr GameTime EmptyDungeonTimeout = 15 * 60 * 1000; // 15 minutes
	};
}

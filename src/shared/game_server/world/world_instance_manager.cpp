// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_instance_manager.h"
#include "regular_update.h"

#include "base/clock.h"
#include "base/heap_memory.h"
#include "base/timer_queue.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

#include "solid_visibility_grid.h"
#include "tiled_unit_finder.h"
#include "tiled_unit_finder_tile.h"
#include "log/default_log_levels.h"
#include "game/time_of_day.h"

namespace mmo
{
	WorldInstanceManager::WorldInstanceManager(asio::io_context& ioContext,
		Universe& universe,
		const proto::Project& project, 
		IdGenerator<uint64>& objectIdGenerator, ITriggerHandler& triggerHandler, const ConditionMgr& conditionMgr)
		: m_universe(universe)
		, m_project(project)
		, m_objectIdGenerator(objectIdGenerator)
		, m_conditionMgr(conditionMgr)
		, m_updateTimer(ioContext)
		, m_lastTick(GetAsyncTimeMs())
		, m_triggerHandler(triggerHandler)
	{
		// Every way an instance can end fires this signal.
		instanceDestroyed.connect([this](const InstanceId&)
			{
				m_heapRelease.OnMemoryFreed(GetAsyncTimeMs());
			});

		ScheduleNextUpdate();
	}

	WorldInstance& WorldInstanceManager::CreateInstance(const MapId mapId)
	{
		return AddInstance(mapId, InstanceId{});
	}

	WorldInstance* WorldInstanceManager::CreateInstanceWithId(const MapId mapId, const InstanceId instanceId)
	{
		if (instanceId.is_nil() || GetInstanceById(instanceId) || !m_project.maps.getById(mapId))
		{
			return nullptr;
		}

		return &AddInstance(mapId, instanceId);
	}

	void WorldInstanceManager::PrepareMap(const MapId mapId)
	{
		if (const proto::MapEntry* map = m_project.maps.getById(mapId))
		{
			m_mapStaticData.Prepare(map->directory());
		}
	}

	void WorldInstanceManager::CreateInstanceWhenLoaded(const MapId mapId, const InstanceId instanceId, std::function<void(bool)> done)
	{
		const proto::MapEntry* map = m_project.maps.getById(mapId);
		if (!map || m_mapStaticData.IsReady(map->directory()))
		{
			done(CreateInstanceWithId(mapId, instanceId) != nullptr);
			return;
		}

		m_mapStaticData.Prepare(map->directory());
		m_instanceOrders.push_back({ mapId, instanceId, std::move(done) });
	}

	bool WorldInstanceManager::WithdrawInstance(const InstanceId instanceId)
	{
		return std::erase_if(m_instanceOrders, [&instanceId](const InstanceOrder& order) { return order.instanceId == instanceId; }) > 0;
	}

	void WorldInstanceManager::WithdrawAllInstances()
	{
		m_instanceOrders.clear();
	}

	void WorldInstanceManager::CreateOrderedInstances()
	{
		// Taken out first: creating an instance runs triggers and signals, which may order or withdraw others.
		std::vector<InstanceOrder> ready;
		std::erase_if(m_instanceOrders, [this, &ready](InstanceOrder& order)
		{
			if (!m_mapStaticData.IsReady(m_project.maps.getById(order.mapId)->directory()))
			{
				return false;
			}
			ready.push_back(std::move(order));
			return true;
		});

		for (const InstanceOrder& order : ready)
		{
			order.done(CreateInstanceWithId(order.mapId, order.instanceId) != nullptr);
		}
	}

	WorldInstance& WorldInstanceManager::AddInstance(const MapId mapId, const InstanceId instanceId)
	{
		constexpr int32 maxWorldSize = 64;

		WorldInstance* createdInstance = nullptr;
		{
			std::unique_lock lock{ m_worldInstanceMutex };
			createdInstance = m_worldInstances.emplace_back(std::make_unique<WorldInstance>(*this, m_universe, m_objectIdGenerator, m_project, mapId,
				std::make_unique<SolidVisibilityGrid>(makeVector(maxWorldSize, maxWorldSize)),
				std::make_unique<TiledUnitFinder>(33.3333f),
				m_triggerHandler, m_conditionMgr, instanceId)).get();

			instanceCreated(createdInstance->GetId());
		}

		// Raised here rather than by the constructor: the triggers get a finished instance which the
		// manager already knows, and they run without the manager's lock being held.
		createdInstance->RaiseInstanceTrigger(trigger_event::OnInstanceCreated, nullptr);

		return *createdInstance;
	}

	void WorldInstanceManager::SetTimeOfDay(const GameTime timeOfDay, const uint32 transitionMs)
	{
		const GameTime target = timeOfDay % constants::OneDay;
		ILOG("Time of day set to " << FormatTimeOfDay(target) << " by the realm");

		// Under the same lock CreateInstance holds while a new instance reads the offset
		std::unique_lock lock{ m_worldInstanceMutex };
		m_timeOfDayOffset = (target + constants::OneDay - GetSystemTimeOfDay()) % constants::OneDay;
		for (const auto& instance : m_worldInstances)
		{
			instance->SetTimeOfDay(target, transitionMs);
		}
	}

	GameTime WorldInstanceManager::GetTimeOfDay() const
	{
		return (GetSystemTimeOfDay() + m_timeOfDayOffset) % constants::OneDay;
	}

	void WorldInstanceManager::ForEachInstance(const std::function<void(WorldInstance& instance)>& callback) const
	{
		for (const std::unique_ptr<WorldInstance>& instance : m_worldInstances)
		{
			callback(*instance);
		}
	}

	WorldInstance* WorldInstanceManager::GetInstanceById(InstanceId instanceId)
	{
		const auto it = std::find_if(m_worldInstances.begin(), m_worldInstances.end(), [instanceId](const std::unique_ptr<WorldInstance>& instance)
		{
			return instance->GetId() == instanceId;
		});

		if (it == m_worldInstances.end())
		{
			return nullptr;
		}

		return it->get();
	}

	void WorldInstanceManager::DestroyInstance(InstanceId instanceId)
	{
		std::unique_lock lock{ m_worldInstanceMutex };

		const auto it = std::find_if(m_worldInstances.begin(), m_worldInstances.end(), [&instanceId](const std::unique_ptr<WorldInstance>& instance)
		{
			return instance->GetId() == instanceId;
		});

		if (it == m_worldInstances.end())
		{
			WLOG("Tried to destroy instance " << instanceId << " but it was not found");
			return;
		}

		ILOG("Destroying world instance " << instanceId << " of map " << (*it)->GetMapId());
		m_emptyDungeonTimestamps.erase(instanceId);

		// Fire signal before erasing (so listeners can react while the instance still exists)
		instanceDestroyed(instanceId);
		m_worldInstances.erase(it);
	}

	void WorldInstanceManager::DestroyAllInstances()
	{
		std::vector<InstanceId> instanceIds;
		{
			std::unique_lock lock{ m_worldInstanceMutex };
			for (const auto& instance : m_worldInstances)
			{
				instanceIds.push_back(instance->GetId());
			}
		}

		for (const InstanceId& instanceId : instanceIds)
		{
			DestroyInstance(instanceId);
		}
	}

	void WorldInstanceManager::CheckEmptyDungeonInstances()
	{
		const auto now = GetAsyncTimeMs();

		// Collect instance ids that need to be destroyed (can't destroy while iterating)
		std::vector<InstanceId> toDestroy;

		for (const auto& worldInstance : m_worldInstances)
		{
			// Only track non-persistent (dungeon/raid/etc.) instances
			if (worldInstance->IsPersistent())
			{
				continue;
			}

			const InstanceId id = worldInstance->GetId();
			const bool hasPlayers = worldInstance->IsOccupied();

			if (!hasPlayers)
			{
				// Instance is empty - start or check timer
				const auto emptyIt = m_emptyDungeonTimestamps.find(id);
				if (emptyIt == m_emptyDungeonTimestamps.end())
				{
					// First time this instance is empty - start tracking
					m_emptyDungeonTimestamps[id] = now;
					DLOG("Dungeon instance " << id << " is now empty, starting " << (EmptyDungeonTimeout / 60000) << " minute countdown");
				}
				else if (now - emptyIt->second >= EmptyDungeonTimeout)
				{
					// Timeout reached - mark for destruction
					toDestroy.push_back(id);
				}
			}
			else
			{
				// Instance has players - remove from empty tracking
				m_emptyDungeonTimestamps.erase(id);
			}
		}

		// Destroy empty instances (outside the iteration loop)
		// Need to unlock and use the public method which takes its own lock
		for (const auto& id : toDestroy)
		{
			// Erase directly since we already hold the lock
			const auto it = std::find_if(m_worldInstances.begin(), m_worldInstances.end(), [&id](const std::unique_ptr<WorldInstance>& instance)
			{
				return instance->GetId() == id;
			});

			if (it != m_worldInstances.end())
			{
				ILOG("Destroying empty dungeon instance " << id << " for map " << (*it)->GetMapId() << " after " << (EmptyDungeonTimeout / 60000) << " minutes of inactivity");
				m_emptyDungeonTimestamps.erase(id);
				instanceDestroyed(id);
				m_worldInstances.erase(it);
			}
		}
	}
	
	void WorldInstanceManager::OnUpdate()
	{
		const auto timestamp = GetAsyncTimeMs();
		const auto deltaSeconds = static_cast<float>(timestamp - m_lastTick) / 1000.0f;
		m_lastTick = timestamp;
		
		const RegularUpdate update{ timestamp, deltaSeconds };

		// Outside of Update, which holds the lock that creating an instance needs.
		CreateOrderedInstances();

		const auto tickBegin = TickStatistics::Clock::now();
		Update(update);
		if (const auto summary = m_tickStatistics.Add(tickBegin, TickStatistics::Clock::now()))
		{
			std::ostringstream figures;
			figures << std::fixed << std::setprecision(1) << "average " << summary->averageMs << " ms, longest " << summary->longestMs << " ms";
			ILOG("World ticks of the last minute: " << summary->ticks << ", " << figures.str() << ", " << summary->slowTicks << " over 30 ms");
		}

		ScheduleNextUpdate();
	}

	void WorldInstanceManager::Update(const RegularUpdate& update)
	{
		std::unique_lock lock{ m_worldInstanceMutex };

		// Stream nav pages once per map, not once per instance sharing it.
		m_mapStaticData.Update();

		for (const auto& worldInstance : m_worldInstances)
		{
			worldInstance->Update(update);
		}

		// Check for empty dungeon instances that should be cleaned up
		CheckEmptyDungeonInstances();

		if (m_heapRelease.IsDue(update.GetTimestamp()))
		{
			ReleaseUnusedHeap();
		}
	}

	void WorldInstanceManager::ScheduleNextUpdate()
	{
		if (m_stopped)
		{
			return;
		}

		m_updateTimer.expires_from_now(std::chrono::milliseconds(30));
		m_updateTimer.async_wait([this](const asio::error_code& error) { if (!error) OnUpdate(); });
	}

	void WorldInstanceManager::Stop()
	{
		m_stopped = true;

		asio::error_code error;
		m_updateTimer.cancel(error);
	}
}

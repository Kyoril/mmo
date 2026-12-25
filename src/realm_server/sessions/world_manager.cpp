// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_manager.h"
#include "world.h"
#include "log/default_log_levels.h"

#include <vector>

#include "base/macros.h"

#include <cassert>


namespace mmo
{
	WorldManager::WorldManager(
	    MessageBus& bus,
	    AfterWrites afterWrites,
	    size_t capacity)
		: m_characterClaims(bus, std::move(afterWrites))
		, m_capacity(capacity)
	{
	}

	WorldManager::~WorldManager() = default;

	void WorldManager::WorldDisconnected(World & world)
	{
		std::scoped_lock<std::mutex> lock{ m_worldsMutex};

		const auto p = std::find_if(
			m_worlds.begin(),
			m_worlds.end(),
			[&world](const std::shared_ptr<World> &p)
		{
			return (&world == p.get());
		});
		ASSERT(p != m_worlds.end());
		m_worlds.erase(p);
	}
	
	bool WorldManager::HasCapacityBeenReached()
	{
		std::scoped_lock<std::mutex> lock{ m_worldsMutex };
		return m_worlds.size() >= m_capacity;
	}

	void WorldManager::AddWorld(const std::shared_ptr<World> added)
	{
		std::scoped_lock<std::mutex> lock{m_worldsMutex};

		ASSERT(added);
		m_worlds.push_back(added);
	}

	std::shared_ptr<World> WorldManager::GetWorldById(const NodeId nodeId)
	{
		std::scoped_lock lock{ m_worldsMutex };

		const auto it = std::find_if(m_worlds.begin(), m_worlds.end(), [nodeId](const std::shared_ptr<World>& world)
		{
			return world->GetNodeId() == nodeId;
		});
		return it != m_worlds.end() ? *it : nullptr;
	}

	std::shared_ptr<World> WorldManager::GetWorldByName(const String& name)
	{
		std::scoped_lock lock{ m_worldsMutex };

		// Whoever fails to log in has a name as well.
		const auto it = std::find_if(m_worlds.begin(), m_worlds.end(), [&name](const std::shared_ptr<World>& world)
		{
			return world->IsAuthenticated() && world->GetWorldName() == name;
		});
		return it != m_worlds.end() ? *it : nullptr;
	}

	std::shared_ptr<World> WorldManager::GetWorldByWorldId(const uint64 worldId)
	{
		std::scoped_lock lock{ m_worldsMutex };

		const auto it = std::ranges::find_if(m_worlds, [worldId](const std::shared_ptr<World>& world)
		{
			return world->IsAuthenticated() && world->GetWorldId() == worldId;
		});
		return it != m_worlds.end() ? *it : nullptr;
	}

	void WorldManager::DisconnectOlderConnections(const World& world)
	{
		// Copied out for the same reason as in DisconnectAll.
		std::vector<std::shared_ptr<World>> older;
		{
			std::scoped_lock lock{ m_worldsMutex };
			for (const auto& other : m_worlds)
			{
				if (other.get() != &world && other->IsAuthenticated() && other->GetWorldId() == world.GetWorldId())
				{
					older.push_back(other);
				}
			}
		}

		for (const auto& other : older)
		{
			WLOG("World node " << other->GetWorldName() << " logged in again - dropping its previous connection");
			other->Disconnect();
		}
	}

	void WorldManager::DisconnectAll()
	{
		// Copy out under the lock: Disconnect() removes the world from this manager, which takes
		// the same mutex.
		std::vector<std::shared_ptr<World>> worlds;
		{
			std::scoped_lock scopedLock{ m_worldsMutex };
			worlds.assign(m_worlds.begin(), m_worlds.end());
		}

		for (const auto& world : worlds)
		{
			world->Disconnect();
		}
	}

	void WorldManager::ForEachNode(const std::function<void(World&)>& callback)
	{
		std::scoped_lock scopedLock{ m_worldsMutex };
		for (const auto& world : m_worlds)
		{
			if (world->IsAuthenticated())
			{
				callback(*world);
			}
		}
	}

	size_t WorldManager::GetWorldCount()
	{
		std::scoped_lock scopedLock{ m_worldsMutex };
		return m_worlds.size();
	}
}

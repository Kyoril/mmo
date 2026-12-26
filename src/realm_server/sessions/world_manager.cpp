// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_manager.h"

#include "world.h"

#include <utility>

namespace mmo
{
	WorldManager::WorldManager(MessageBus& bus, AfterWrites afterWrites, CharacterClaims::StoreNode storeNode)
		: m_characterClaims(bus, std::move(afterWrites), std::move(storeNode))
	{
	}

	WorldManager::~WorldManager() = default;

	void WorldManager::AddWorld(const std::shared_ptr<World>& added)
	{
		ASSERT(added);
		m_worlds[added->GetNodeId()] = added;
	}

	void WorldManager::RemoveWorld(const World& world)
	{
		m_worlds.erase(world.GetNodeId());
	}

	std::shared_ptr<World> WorldManager::GetWorldById(const NodeId nodeId) const
	{
		const auto it = m_worlds.find(nodeId);
		return it != m_worlds.end() ? it->second : nullptr;
	}

	std::shared_ptr<World> WorldManager::GetWorldByName(const String& name) const
	{
		for (const auto& [id, world] : m_worlds)
		{
			if (world->GetWorldName() == name)
			{
				return world;
			}
		}
		return nullptr;
	}
}

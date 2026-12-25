// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_node_link.h"

#include "sessions/world.h"
#include "sessions/world_manager.h"

namespace mmo
{
	RealmNodeLink::RealmNodeLink(WorldManager& worldManager)
		: m_worldManager(worldManager)
	{
	}

	void RealmNodeLink::Connect(World& world, OperationsService& service) const
	{
		world.loggedIn.connect([&service](const World& node) { service.OnNodeReady(node.GetNodeId()); });
	}

	void RealmNodeLink::SendTimeOfDay(const GameTime timeOfDay, const uint32 transitionMs)
	{
		m_worldManager.ForEachNode([timeOfDay, transitionMs](const World& world) { world.SendTimeOfDay(timeOfDay, transitionMs); });
	}

	void RealmNodeLink::SwitchSubsystem(const game::Subsystem subsystem, const bool isEnabled)
	{
		m_worldManager.ForEachNode([subsystem, isEnabled](World& world) { world.SendSetSubsystemEnabled(subsystem, isEnabled); });
	}

	void RealmNodeLink::SendTimeOfDayTo(const NodeId node, const GameTime timeOfDay)
	{
		if (const std::shared_ptr<World> world = m_worldManager.GetWorldById(node))
		{
			world->SendTimeOfDay(timeOfDay, 0);
		}
	}

	void RealmNodeLink::SwitchSubsystemOf(const NodeId node, const game::Subsystem subsystem, const bool isEnabled)
	{
		if (const std::shared_ptr<World> world = m_worldManager.GetWorldById(node))
		{
			world->SendSetSubsystemEnabled(subsystem, isEnabled);
		}
	}

	void RealmNodeLink::StopAll()
	{
		m_worldManager.ForEachNode([](World& world) { world.SendShutdown(); });
	}
}

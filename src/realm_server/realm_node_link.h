// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "services/operations/operations_service.h"

namespace mmo
{
	class World;
	class WorldManager;

	/// Connects the operations service with the world nodes: passes its orders on, and tells it which nodes
	/// have logged in.
	class RealmNodeLink final : public IRealmNodes, public NonCopyable
	{
	public:
		explicit RealmNodeLink(WorldManager& worldManager);

		/// Lets the service know when a new world node has logged in.
		/// @param service Must outlive the connection of the node.
		void Connect(World& world, OperationsService& service) const;

	public:
		/// @copydoc IRealmNodes::SendTimeOfDay
		void SendTimeOfDay(GameTime timeOfDay, uint32 transitionMs) override;

		/// @copydoc IRealmNodes::SwitchSubsystem
		void SwitchSubsystem(game::Subsystem subsystem, bool isEnabled) override;

		/// @copydoc IRealmNodes::SendTimeOfDayTo
		void SendTimeOfDayTo(NodeId node, GameTime timeOfDay) override;

		/// @copydoc IRealmNodes::SwitchSubsystemOf
		void SwitchSubsystemOf(NodeId node, game::Subsystem subsystem, bool isEnabled) override;

		/// @copydoc IRealmNodes::StopAll
		void StopAll() override;

	private:
		WorldManager& m_worldManager;
	};
}

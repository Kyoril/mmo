// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "motd_manager.h"
#include "operations_messages.h"
#include "shutdown_manager.h"
#include "time_of_day_manager.h"
#include "realm_server/hub_records.h"

#include "game/subsystem.h"
#include "node_id.h"

#include <map>

namespace mmo
{
	/// What the service orders from the world nodes that are logged in.
	class IRealmNodes
	{
	public:
		virtual ~IRealmNodes() = default;

		/// Tells every node the time of day, in milliseconds since midnight.
		/// @param transitionMs How long clients blend over.
		virtual void SendTimeOfDay(GameTime timeOfDay, uint32 transitionMs) = 0;

		/// Switches a feature on every node.
		virtual void SwitchSubsystem(game::Subsystem subsystem, bool isEnabled) = 0;

		/// Tells one node the time of day.
		virtual void SendTimeOfDayTo(NodeId node, GameTime timeOfDay) = 0;

		/// Switches a feature on one node.
		virtual void SwitchSubsystemOf(NodeId node, game::Subsystem subsystem, bool isEnabled) = 0;

		/// Tells every node to end.
		virtual void StopAll() = 0;
	};

	/// Owns what concerns the whole realm: message of the day, time of day, announced shutdown and switched
	/// features. The workers have a copy, which the events keep up to date.
	class OperationsService final : public NonCopyable
	{
	public:
		/// @param nodes Must outlive the service.
		/// @param clock,scheduler Time and timers of the countdown, see ShutdownManager.
		/// @param records What the last hub left behind, and where changes are stored. Must outlive the service.
		/// @param systemTimeOfDay,systemSeconds Only replaced by tests.
		OperationsService(MessageBus& bus, AsyncMOTDDatabase& database, IRealmNodes& nodes, String realmName, HubRecords& records, ShutdownManager::Clock clock, ShutdownManager::Scheduler scheduler,
			TimeOfDayManager::SystemTimeOfDayProvider systemTimeOfDay = nullptr, std::function<uint64()> systemSeconds = nullptr);

	public:
		/// The workers and nodes of the last hub are here. A shutdown that is due waits for this.
		void Open();

		/// Whether an announced shutdown goes on.
		[[nodiscard]] bool IsShutdownPending() const { return m_shutdown.IsPending(); }

		/// Whether the realm ends right now.
		[[nodiscard]] bool IsShuttingDown() const { return m_shutdown.IsShuttingDown(); }

		/// Tells a node that has just logged in the time of day and what was switched before it came.
		void OnNodeReady(NodeId node);

		/// Ends the realm now. For a process that was told to end.
		void StopNow();

	public:
		/// Fired once when a shutdown is due, before anybody is logged out.
		signal<void()> stopping;

		/// Fired once when the players are logged out and the nodes have the order to end.
		signal<void()> nodesStopped;

	private:
		static constexpr Endpoint Self = Endpoint::Service(ServiceId::Operations);

		[[nodiscard]] RealmStateKnown Describe() const;
		[[nodiscard]] ShutdownState GetShutdownState() const;
		bool Switch(uint8 id, bool isEnabled);
		void Restore(const HubStateData& last);
		void Stop();
		void StopNodes();

	private:
		MessageBus& m_bus;
		IRealmNodes& m_nodes;
		String m_realmName;
		HubRecords& m_records;
		std::function<uint64()> m_systemSeconds;
		bool m_isOpen = false;

		/// The shutdown became due before Open.
		bool m_isStopDue = false;
		MOTDManager m_motd;
		TimeOfDayManager m_timeOfDay;
		ShutdownManager m_shutdown;

		/// Every feature that was switched since the start, with its last state.
		std::map<game::Subsystem, bool> m_switches;

		scoped_connection m_motdChanged;
		scoped_connection m_timeOfDayChanged;
		scoped_connection m_announced;
		scoped_connection m_shutdownDue;
	};
}

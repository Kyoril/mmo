// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "cluster_report.h"
#include "login_connector.h"
#include "realm_context.h"
#include "realm_databases.h"
#include "repeating_timer.h"
#include "gathering.h"
#include "hub_records.h"
#include "messaging/hub_server.h"
#include "nodes/node_server.h"
#include "services/administration/account_deletion_service.h"
#include "services/channels/channel_service.h"
#include "services/directory/directory_service.h"
#include "services/friends/friend_service.h"
#include "services/gate/gate_service.h"
#include "services/groups/group_service.h"
#include "services/guilds/guild_service.h"
#include "services/operations/operations_service.h"
#include "services/placement/placement_service.h"

#include "base/non_copyable.h"
#include "base/signal.h"

#include <memory>
#include <optional>

namespace mmo
{
	class WebService;

	/// The part of the realm there is only one of: the services, the world nodes and their shards, the connection to the login
	/// server and the REST API. The workers are in this process or log in here.
	class Hub final : public NonCopyable
	{
	public:
		/// Creates the services. Workers of this process can be created afterwards, but nothing is answered from the database
		/// before Load.
		/// @param records Has to be loaded and to outlive this object.
		explicit Hub(const RealmContext& context, RealmDatabases& databases, HubRecords& records);

		~Hub() override;

	public:
		/// Fired once at the end of a shutdown, when nodes and other processes are gone or did not go in time.
		signal<void()> finished;

	public:
		/// Whether world nodes can log in. If not, there was no secure randomness.
		[[nodiscard]] bool IsUsable() const { return m_nodeServer.IsUsable(); }

		/// Introduces the worker of this process.
		void AddOwnWorker(WorkerId worker);

		/// Loads guilds and groups. Runs the io service until they are there.
		/// @returns false if the process was told to end meanwhile.
		[[nodiscard]] bool Load();

		/// Lets workers of other processes log in, if this one has none.
		[[nodiscard]] bool OpenForWorkers();

		/// Waits for the workers and world nodes of the last hub, and opens the services. Runs the io service until then.
		/// @returns false if the process was told to end meanwhile.
		[[nodiscard]] bool Gather();

		/// Logs in at the login server and opens the REST API.
		[[nodiscard]] bool Open();

		/// Ends the realm without a countdown.
		void StopNow();

		/// Whether the realm is shutting down, as opposed to this process only.
		[[nodiscard]] bool IsRealmEnding() const { return m_operations.IsShuttingDown(); }

		/// Closes everything at once.
		/// @param isRealmOver Whether workers and world nodes are told that the realm ends. If not, they go on and wait for the next hub.
		void Close(bool isRealmOver);

	private:
		void ConnectNodes();
		void OnWorkerGone(WorkerId worker);
		void FinishOnceEmpty(GameTime deadline);

	private:
		RealmContext m_context;
		RealmDatabases& m_databases;
		HubRecords& m_records;
		Gathering m_gathering;
		std::shared_ptr<LoginConnector> m_loginConnector;
		DirectoryService m_directory;
		GateService m_gate;
		NodeServer m_nodeServer;
		OperationsService m_operations;
		FriendService m_friends;

		/// Has to exist before the guilds and groups are loaded, which it hears about.
		PlacementService m_placement;
		GuildService m_guilds;
		ChannelService m_channels;
		GroupService m_groups;
		ClusterReport m_clusterReport;
		AccountDeletionService m_accountDeletions;
		std::unique_ptr<WebService> m_webService;

		/// nullptr if the worker is in this process, and before everything is loaded: what a worker asks has to be answered.
		std::unique_ptr<HubServer> m_hubServer;
		scoped_connection_container m_connections;
		std::optional<RepeatingTimer> m_linkTimer;
		std::optional<RepeatingTimer> m_serviceTimer;
		std::optional<RepeatingTimer> m_channelTimer;
	};
}

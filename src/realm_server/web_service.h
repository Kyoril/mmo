// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "web_client.h"

#include "base/clock.h"
#include "web_services/web_service.h"

namespace mmo
{
	class ClusterReport;
	struct IDatabase;
	class MessageBus;
	class WorldManager;

	namespace proto
	{
		class Project;
	}

	/// The REST API of the realm.
	class WebService final
		: public web::WebService
	{
	public:
		/// Creates a web service for realm server administration.
		/// @param worldManager Knows the names of the world nodes.
		explicit WebService(
			asio::io_service& service,
			uint16 port,
			const asio::ip::address& bindAddress,
			String password,
			IDatabase& database,
			MessageBus& bus,
			WorldManager& worldManager,
			ClusterReport& clusterReport,
			const proto::Project& project
		);

		/// Gets the database instance.
		[[nodiscard]] IDatabase& GetDatabase() const { return m_database; }

		/// Gets the way to the services.
		[[nodiscard]] MessageBus& GetMessageBus() const { return m_bus; }

		/// Gets the world manager, for the names of the world nodes.
		[[nodiscard]] WorldManager& GetWorldManager() const { return m_worldManager; }

		/// Gets the report that /cluster answers with.
		[[nodiscard]] ClusterReport& GetClusterReport() const { return m_clusterReport; }

		/// Gets the game data, for the names in it.
		[[nodiscard]] const proto::Project& GetProject() const { return m_project; }

		/// Returns the time this service started.
		[[nodiscard]] GameTime GetStartTime() const { return m_startTime; }

		/// Gets the configured admin password.
		[[nodiscard]] const String& GetPassword() const { return m_password; }

		/// Creates a web client instance for a new connection.
		WebClientPtr createClient(std::shared_ptr<Client> connection) override;

	private:
		IDatabase& m_database;
		MessageBus& m_bus;
		WorldManager& m_worldManager;
		ClusterReport& m_clusterReport;
		const proto::Project& m_project;
		const GameTime m_startTime;
		const String m_password;
	};
}

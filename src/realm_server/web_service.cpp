// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "web_service.h"

namespace mmo
{
	WebService::WebService(asio::io_service& service, const uint16 port, const asio::ip::address& bindAddress, String password, IDatabase& database, MessageBus& bus,
		WorldManager& worldManager, ClusterReport& clusterReport, const proto::Project& project)
		: web::WebService(service, port, bindAddress)
		, m_database(database)
		, m_bus(bus)
		, m_worldManager(worldManager)
		, m_clusterReport(clusterReport)
		, m_project(project)
		, m_startTime(GetAsyncTimeMs())
		, m_password(std::move(password))
	{
	}

	web::WebService::WebClientPtr WebService::createClient(std::shared_ptr<Client> connection)
	{
		return std::make_shared<WebClient>(*this, std::move(connection));
	}
}

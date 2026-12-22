// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "web_services/web_client.h"

namespace mmo
{
	class AsyncDatabase;
	struct IDatabase;
	class WebService;

	class WebClient
		: public web::WebClient
		, public std::enable_shared_from_this<WebClient>
	{
	public:

		/// Creates a web client handler for the realm server API.
		explicit WebClient(
		    WebService &webService,
		    std::shared_ptr<Client> connection);

	public:

		/// Handles an incoming HTTP request.
		virtual void handleRequest(const net::http::IncomingRequest &request, web::WebResponse &response) override;

	private:

		/// GET /shutdown: reports whether a shutdown is pending and the seconds remaining.
		void handleGetShutdown(const net::http::IncomingRequest& request, web::WebResponse& response) const;
		/// POST /shutdown: schedules a graceful realm shutdown ('delay' in seconds, default 0 = now).
		void handleShutdown(const net::http::IncomingRequest& request, web::WebResponse& response) const;
		/// POST /shutdown/cancel: cancels the pending shutdown.
		void handleCancelShutdown(const net::http::IncomingRequest& request, web::WebResponse& response) const;
		/// Handles a world creation request.
		void handleCreateWorld(const net::http::IncomingRequest& request, web::WebResponse& response) const;
		/// Handles a Message of the Day query.
		void handleGetMotd(const net::http::IncomingRequest& request, web::WebResponse& response) const;
		/// Handles a Message of the Day update.
		void handleSetMotd(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /subsystem: switches a subsystem realm-wide ('name=BUG_REPORT', 'enabled=0|1').
		void handleSetSubsystem(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// GET /time-of-day: reports the realm-wide time of day, the system time and the override offset.
		void handleGetTimeOfDay(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /time-of-day: sets the time of day ('time=HH:MM[:SS]') or returns to the system time
		/// ('reset=1'), with an optional client transition length in seconds ('transition').
		void handleSetTimeOfDay(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// GET /shards: lists the shards of all persistent maps and the login queues.
		void handleGetShards(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /shards/drain: stops a shard ('id') from attracting players, so it closes once empty.
		void handleDrainShard(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// Closes a shard after a countdown. Its players move to others.
		void handleCloseShard(const net::http::IncomingRequest& request, web::WebResponse& response) const;

	private:
		WebService& m_service;
	};
}

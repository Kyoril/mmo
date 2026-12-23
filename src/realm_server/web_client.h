// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "web_services/web_client.h"
#include "node_id.h"
#include "base/typedefs.h"

#include <optional>

namespace mmo
{
	class AsyncDatabase;
	struct IDatabase;
	class ShardService;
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

		/// GET /cluster: describes nodes, shards, dungeon instances, limits and queues, a few seconds old at most.
		void handleGetCluster(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// GET /shards: lists the shards of all persistent maps and the login queues.
		void handleGetShards(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /shards/drain: stops a shard ('id') from attracting players, so it closes once empty.
		void handleDrainShard(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// GET /nodes: lists the world nodes and who is in a dungeon on them.
		void handleGetNodes(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /nodes/retire: moves everybody off a node ('name') and shuts it down ('countdown' in seconds).
		void handleRetireNode(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /nodes/retire/cancel: takes a retiring node ('name') back into the pool.
		void handleCancelRetiring(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// POST /shards/close: closes a shard ('id') after a countdown ('countdown' in seconds). Its players move to others.
		void handleCloseShard(const net::http::IncomingRequest& request, web::WebResponse& response) const;

		/// The next GET /cluster has to show what an order has just changed.
		void InvalidateClusterReport() const;

		/// Finds the world node with the given name ('name'), or returns 0.
		[[nodiscard]] NodeId FindNodeByName(const net::http::IncomingRequest& request) const;

		/// Reads 'countdown', by default the one of the configuration. Answers the request itself if it is invalid.
		[[nodiscard]] std::optional<GameTime> ReadCountdown(const net::http::IncomingRequest& request, web::WebResponse& response, const ShardService& shards) const;

	private:
		WebService& m_service;
	};
}

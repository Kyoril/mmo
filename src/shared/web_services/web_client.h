// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "http/http_client.h"
#include "http/http_incoming_request.h"
#include "http/http_outgoing_answer.h"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace mmo
{
	namespace web
	{
		class WebService;

		typedef net::http::OutgoingAnswer WebResponse;

		class WebClient;

		/// The answer to a request that is not ready yet. Whoever will answer holds it. Belongs to the thread
		/// that runs the connection.
		class PendingAnswer final : public NonCopyable
		{
		public:
			explicit PendingAnswer(std::weak_ptr<WebClient> client);

			/// Answers the request. Only the first answer counts, and none if the caller is gone.
			/// @param type The type of the content, "application/json" for example.
			void Send(net::http::OutgoingAnswer::Status status, const String& type, const String& content);

		private:
			std::weak_ptr<WebClient> m_client;
		};

		class WebClient
			: public net::http::IClientListener
			, public std::enable_shared_from_this<WebClient>
		{
		public:

			typedef net::http::Client Client;
			using RouteHandler = std::function<void(const net::http::IncomingRequest&, WebResponse&)>;

			/// Answers during the call or later. The request is only valid during the call.
			using DeferredHandler = std::function<void(const net::http::IncomingRequest&, std::shared_ptr<PendingAnswer>)>;

			explicit WebClient(
			    WebService &webService,
			    std::shared_ptr<Client> connection);
			virtual ~WebClient();

			virtual void connectionLost();
			virtual void connectionMalformedPacket();
			virtual PacketParseResult connectionPacketReceived(net::http::IncomingRequest &packet);

			WebService &getService() const;
			Client &getConnection() const;

			virtual void handleRequest(const net::http::IncomingRequest &request,
			                           WebResponse &response) = 0;

		protected:

			/// Registers a handler for the given HTTP method and path.
			void RegisterRoute(net::http::IncomingRequest::Type method, std::string path, RouteHandler handler);

			/// Registers a handler that may answer later. Until then the connection takes no other request.
			void RegisterDeferredRoute(net::http::IncomingRequest::Type method, std::string path, DeferredHandler handler);

			/// Dispatches the request to a registered route handler, or sends a 404 response.
			void DispatchRoute(const net::http::IncomingRequest& request, WebResponse& response);

		private:
			friend class PendingAnswer;

			void SendDeferred(net::http::OutgoingAnswer::Status status, const String& type, const String& content);

		private:

			WebService &m_webService;
			std::shared_ptr<Client> m_connection;
			std::unordered_map<std::string, RouteHandler> m_routes;

			/// Whether a request waits for its answer.
			bool m_isAnswerPending = false;
		};
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "web_services/web_client.h"

namespace mmo
{
	class WebService;

	/// Answers the REST requests of one connection, see docs/realm_server_api.md. Asks the services by messages and
	/// answers once they do.
	class WebClient final
		: public web::WebClient
	{
	public:
		/// Creates a web client handler for the realm server API.
		explicit WebClient(WebService& webService, std::shared_ptr<Client> connection);

		/// Handles an incoming HTTP request.
		void handleRequest(const net::http::IncomingRequest& request, web::WebResponse& response) override;

	private:
		WebService& m_service;
	};
}

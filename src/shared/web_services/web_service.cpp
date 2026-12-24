// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "web_service.h"
#include "web_client.h"
#include "base/constants.h"
#include "http/http_incoming_request.h"
#include "log/default_log_levels.h"

namespace mmo
{
	namespace web
	{
		WebService::WebService(
		    asio::io_service &service,
		    uint16 port,
		    const asio::ip::address &bindAddress
		)
			: m_ioService(service)
			, m_server(service, port, std::bind(Client::create, std::placeholders::_1, nullptr), bindAddress)
		{
			m_server.connected().connect([this](std::shared_ptr<Client> connection)
			{
				auto client = createClient(connection);
				{
					std::scoped_lock lock{ m_clientsMutex };
					m_clients.push_back(std::move(client));
				}

				// Nobody may fill the memory with requests that never end
				connection->SetMaxReceiveBufferSize(net::http::IncomingRequest::MaxHeaderSize + net::http::IncomingRequest::MaxBodySize + 4);

				// Last: the login server has a second io thread, which may read the request at once. Without
				// a listener the request is dropped and its sender waits for an answer that never comes.
				connection->startReceiving();
			});
			m_server.startAccept();
		}

		WebService::~WebService()
		{
		}

		void WebService::Stop()
		{
			m_server.Stop();

			// Copied out under the lock, then closed without it: close() can complete the
			// connection's pending read on another io thread and call back into
			// clientDisconnected, which takes the same mutex to erase from m_clients -- holding
			// the lock across close() risks that callback blocking on a lock this thread still
			// holds.
			Clients clients;
			{
				std::scoped_lock lock{ m_clientsMutex };
				clients = m_clients;
			}

			for (const auto &client : clients)
			{
				if (client)
				{
					client->getConnection().close();
				}
			}

			std::scoped_lock lock{ m_clientsMutex };
			m_clients.clear();
		}

		void WebService::clientDisconnected(WebClient &client)
		{
			std::scoped_lock lock{ m_clientsMutex };
			for (Clients::iterator i = m_clients.begin(); i != m_clients.end(); ++i)
			{
				if (i->get() == &client)
				{
					m_clients.erase(i);
					return;
				}
			}
		}

		asio::io_service &WebService::getIOService() const
		{
			return m_ioService;
		}
	}
}

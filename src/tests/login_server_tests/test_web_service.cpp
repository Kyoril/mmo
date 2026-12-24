// Copyright (C) 2019 - 2026, Kyoril. All rights reserved.
//
// The login server answers its REST requests on two io threads. These run a real web service over the
// loopback interface to check that a request is answered whichever thread is faster.

#include "catch.hpp"

#include "web_services/web_client.h"
#include "web_services/web_service.h"

#include "asio/io_service.hpp"
#include "asio/ip/tcp.hpp"
#include "asio/write.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace mmo;

namespace
{
	class PingClient final : public web::WebClient
	{
	public:
		using web::WebClient::WebClient;

		void handleRequest(const net::http::IncomingRequest&, web::WebResponse& response) override
		{
			response.finishWithContent("text/plain", "pong", 4);
		}
	};

	/// Takes its time to create the client, as a thread does that loses its core at this point.
	class SlowWebService final : public web::WebService
	{
	public:
		using web::WebService::WebService;

		WebClientPtr createClient(std::shared_ptr<Client> connection) override
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(200));
			return std::make_shared<PingClient>(*this, std::move(connection));
		}
	};

	/// The web service only takes a port number, so a free one has to be found first.
	uint16 FindFreePort()
	{
		asio::io_service io;
		const asio::ip::tcp::acceptor acceptor(io, asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0));
		return acceptor.local_endpoint().port();
	}
}

TEST_CASE("A request that arrives before its client object exists is answered", "[web_service]")
{
	asio::io_service serverIo;
	const uint16 port = FindFreePort();
	SlowWebService service(serverIo, port, asio::ip::address_v4::loopback());

	std::vector<std::thread> threads;
	for (int i = 0; i < 2; ++i)
	{
		threads.emplace_back([&serverIo] { serverIo.run(); });
	}

	asio::io_service clientIo;
	asio::ip::tcp::socket socket(clientIo);
	socket.connect(asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), port));
	const std::string request = "GET /ping HTTP/1.1\r\nHost: localhost\r\n\r\n";
	asio::write(socket, asio::buffer(request));

	std::string answer(4096, '\0');
	size_t received = 0;
	socket.async_read_some(asio::buffer(answer), [&received](const asio::error_code&, const size_t size) { received = size; });
	clientIo.run_for(std::chrono::seconds(10));
	answer.resize(received);

	// The threads first: the service must not go while one of them still answers.
	serverIo.stop();
	for (std::thread& thread : threads)
	{
		thread.join();
	}

	INFO("answer: \"" << answer << "\"");
	CHECK(answer.find("pong") != std::string::npos);
}

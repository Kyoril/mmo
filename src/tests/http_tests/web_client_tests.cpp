// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "web_services/web_client.h"
#include "web_services/web_service.h"

#include "asio/io_service.hpp"
#include "asio/ip/tcp.hpp"
#include "asio/read.hpp"
#include "asio/write.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

using namespace mmo;

namespace
{
	using Type = net::http::IncomingRequest::Type;
	using Status = net::http::OutgoingAnswer::Status;
	using Answers = std::vector<std::shared_ptr<web::PendingAnswer>>;

	/// How many clients exist.
	int g_clients = 0;

	class DeferringClient final : public web::WebClient
	{
	public:
		explicit DeferringClient(web::WebService& service, std::shared_ptr<Client> connection, Answers& waiting)
			: web::WebClient(service, std::move(connection))
		{
			++g_clients;
			RegisterDeferredRoute(Type::Get, "/later", [&waiting](const net::http::IncomingRequest&, std::shared_ptr<web::PendingAnswer> answer)
			{
				waiting.push_back(std::move(answer));
			});
			RegisterDeferredRoute(Type::Get, "/now", [](const net::http::IncomingRequest&, const std::shared_ptr<web::PendingAnswer>& answer)
			{
				answer->Send(Status::OK, "text/plain", "now");
			});
			RegisterRoute(Type::Get, "/direct", [](const net::http::IncomingRequest&, web::WebResponse& response)
			{
				response.finishWithContent("text/plain", "direct", 6);
			});
		}

		~DeferringClient() override { --g_clients; }

		void handleRequest(const net::http::IncomingRequest& request, web::WebResponse& response) override { DispatchRoute(request, response); }
	};

	class DeferringService final : public web::WebService
	{
	public:
		explicit DeferringService(asio::io_service& io, const uint16 port)
			: web::WebService(io, port, asio::ip::address_v4::loopback())
		{
		}

		WebClientPtr createClient(std::shared_ptr<Client> connection) override
		{
			return std::make_shared<DeferringClient>(*this, std::move(connection), waiting);
		}

		Answers waiting;
	};

	/// The web service only takes a port number, so a free one has to be found first.
	uint16 FindFreePort()
	{
		asio::io_service io;
		const asio::ip::tcp::acceptor acceptor(io, asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0));
		return acceptor.local_endpoint().port();
	}

	/// A service and one caller, both in the loop the test runs.
	struct WebFixture
	{
		asio::io_service io;
		uint16 port = FindFreePort();
		DeferringService service{ io, port };
		asio::ip::tcp::socket socket{ io };
		std::string received;
		bool isClosed = false;

		WebFixture()
		{
			socket.connect(asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), port));
			Read();
		}

		void Read()
		{
			socket.async_read_some(asio::buffer(m_buffer), [this](const asio::error_code& error, const size_t size)
			{
				received.append(m_buffer.data(), size);
				if (error)
				{
					isClosed = true;
					return;
				}
				Read();
			});
		}

		void Request(const std::string& path)
		{
			asio::write(socket, asio::buffer("GET " + path + " HTTP/1.1\r\nHost: localhost\r\n\r\n"));
		}

		/// Runs the loop until something is true.
		template<class Condition>
		bool RunUntil(Condition condition)
		{
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
			while (!condition() && std::chrono::steady_clock::now() < end)
			{
				io.run_one_for(std::chrono::milliseconds(50));
			}
			return condition();
		}

		/// Runs whatever is ready.
		void RunReady()
		{
			while (io.run_one_for(std::chrono::milliseconds(20)) > 0)
			{
			}
		}

		void WaitForRequest()
		{
			REQUIRE(RunUntil([this]() { return !service.waiting.empty(); }));
		}

	private:
		std::array<char, 1024> m_buffer{};
	};
}

TEST_CASE_METHOD(WebFixture, "A request can be answered later", "[web_client]")
{
	Request("/later");
	WaitForRequest();
	RunReady();
	REQUIRE(received.empty());

	service.waiting.front()->Send(Status::Conflict, "application/json", "{}");
	REQUIRE(RunUntil([this]() { return received.ends_with("{}"); }));
	CHECK(received == "HTTP/1.1 409 Conflict\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n{}");

	// Only the first answer counts.
	received.clear();
	service.waiting.front()->Send(Status::OK, "text/plain", "again");
	RunReady();
	CHECK(received.empty());
}

TEST_CASE_METHOD(WebFixture, "A deferred route may answer at once", "[web_client]")
{
	Request("/now");
	REQUIRE(RunUntil([this]() { return received.ends_with("now"); }));
	CHECK(received.starts_with("HTTP/1.1 200 OK\r\nConnection: close\r\n"));

	// The connection is ready for the next one.
	received.clear();
	Request("/direct");
	REQUIRE(RunUntil([this]() { return received.ends_with("direct"); }));
	CHECK(received.starts_with("HTTP/1.1 200 OK\r\nConnection: close\r\n"));
}

TEST_CASE_METHOD(WebFixture, "Nothing happens to an answer whose caller is gone", "[web_client]")
{
	Request("/later");
	WaitForRequest();

	SECTION("The caller hung up")
	{
		socket.close();
		RunReady();
	}

	SECTION("The service stopped")
	{
		service.Stop();
	}

	// The answer that nobody has given yet does not keep the client.
	CHECK(g_clients == 0);
	service.waiting.front()->Send(Status::OK, "text/plain", "late");
	RunReady();
	CHECK(received.empty());
}

TEST_CASE_METHOD(WebFixture, "Two requests cannot wait on one connection", "[web_client]")
{
	Request("/later");
	WaitForRequest();
	Request("/direct");
	REQUIRE(RunUntil([this]() { return isClosed; }));
	CHECK(received.empty());
	CHECK(service.waiting.size() == 1);
	service.waiting.front()->Send(Status::OK, "text/plain", "late");
	RunReady();
}

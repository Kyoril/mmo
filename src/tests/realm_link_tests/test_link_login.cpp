// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "link_test_net.h"
#include "version.h"

#include "realm_link/link_client.h"
#include "realm_link/link_server.h"

#include "game_protocol/game_protocol.h"

#include <map>

using namespace mmo;

namespace
{
	const String Password = "PASSWORD";

	/// A hub where a worker and a node may log in.
	struct LoginFixture : LinkTestLoop
	{
		std::map<std::pair<LinkKind, String>, LinkCredentials> accounts{
			{ { LinkKind::Worker, "WORKER" }, MakeCredentials(1, "WORKER", Password) },
			{ { LinkKind::Node, "NODE" }, MakeCredentials(1, "NODE", Password) },
			{ { LinkKind::Node, "NODE2" }, MakeCredentials(2, "NODE2", Password) } };
		CredentialsLookup lookup = [this](const LinkKind kind, const String& name, const std::function<void(std::optional<LinkCredentials>)>& found)
		{
			const auto it = accounts.find({ kind, name });
			const std::optional<LinkCredentials> credentials = it != accounts.end() ? std::optional(it->second) : std::nullopt;
			asio::post(io, [found, credentials]() { found(credentials); });
		};
		std::function<GameTime()> clock = [this]() { return now; };
		LinkPort port{ io, clock, 0, Loopback };
		std::vector<std::unique_ptr<LinkServer>> servers;
		std::vector<LinkClient*> clients;
		std::vector<LinkMember> joined;
		std::vector<LinkMember> adopted;
		std::vector<uint64> lost;
		std::vector<std::pair<uint64, uint8>> received;

		LinkServer& Serve(const LinkServer::Settings& settings, const TokenGenerator& generate = &game::GenerateTicketId)
		{
			servers.push_back(std::make_unique<LinkServer>(port, lookup, clock, settings, [this](const uint64 number, const auth::IncomingPacket& packet)
			{
				received.emplace_back(number, packet.GetId());
				return PacketParseResult::Pass;
			}, generate));
			servers.back()->joined.connect([this](const LinkMember& member) { joined.push_back(member); });
			servers.back()->adopted.connect([this](const LinkMember& member) { adopted.push_back(member); });
			servers.back()->lost.connect([this](const uint64 number) { lost.push_back(number); });
			return *servers.back();
		}

		/// The hub dies, and another process takes its place.
		/// @param known The names it takes over, with their numbers.
		LinkServer& ReplaceHub(std::map<String, uint64> known, const uint64 firstNumber = 50, const uint64 lastNumber = std::numeric_limits<uint64>::max())
		{
			servers.clear();
			return Serve({ LinkKind::Node, {}, { firstNumber, [known = std::move(known)](const String& name, const uint64 number)
			{
				const auto it = known.find(name);
				return it != known.end() && it->second == number;
			} }, lastNumber });
		}

		void Update() override
		{
			port.Update();
			for (const auto& server : servers)
			{
				server->Update();
			}
			for (LinkClient* const client : clients)
			{
				client->Update();
			}
		}
	};

	/// Somebody who logs in.
	struct Visitor
	{
		explicit Visitor(LoginFixture& f, const LinkKind kind, const TokenGenerator& generate = &game::GenerateTicketId)
			: client(f.io, f.clock, kind, {}, constants::OneSecond * 5, [this](const auth::IncomingPacket& packet)
			{
				received.push_back(packet.GetId());
				return PacketParseResult::Pass;
			}, generate)
		{
			client.ready.connect([this](const uint64 number) { ready.push_back(number); });
			client.adopted.connect([this](const uint64 number) { CHECK(client.GetSession() != nullptr); adopted.push_back(number); });
			client.lost.connect([this]() { ++lost; });
			client.replaced.connect([this]() { CHECK(client.GetSession() == nullptr); ++replaced; });
			f.clients.push_back(&client);
		}

		std::vector<uint64> ready;
		std::vector<uint64> adopted;
		int32 lost = 0;
		int32 replaced = 0;
		std::vector<uint8> received;
		LinkClient client;
	};

	void SendEmpty(LinkSession& session, const uint8 id)
	{
		session.SendPacket([id](auth::OutgoingPacket& packet)
		{
			packet.Start(id);
			packet.Finish();
		});
	}

	/// Speaks without knowing the rules.
	struct Stranger final : auth::IConnectionListener
	{
		int32 lost = 0;
		std::vector<uint8> answers;
		std::shared_ptr<auth::Connection> connection;

		explicit Stranger(LoginFixture& f)
			: connection(auth::Connection::create(f.io, this))
		{
			connection->getSocket().connect({ Loopback, f.port.GetPort() });
			connection->startReceiving();
		}

		~Stranger() override { connection->resetListener(); }

		void connectionLost() override { ++lost; }
		void connectionMalformedPacket() override { ++lost; }
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			uint8 result = 0;
			packet >> io::read<uint8>(result);
			answers.push_back(result);
			return PacketParseResult::Pass;
		}
	};
}

TEST_CASE("Workers and nodes log in at the same port", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Worker });
	f.Serve({ LinkKind::Node, {}, { 100 } });
	Visitor worker{ f, LinkKind::Worker };
	Visitor node{ f, LinkKind::Node };
	worker.client.Login("127.0.0.1", f.port.GetPort(), "WORKER", HashOf("WORKER", Password), "10.0.0.1", 77);
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.RunUntil([&]() { return !node.ready.empty(); }));

	CHECK(worker.ready == std::vector<uint64>{ 1 });
	CHECK(node.ready == std::vector<uint64>{ 100 });
	REQUIRE(f.joined.size() == 2);
	CHECK(f.joined[0].credentials.name == "WORKER");
	CHECK(f.joined[0].publicAddress == "10.0.0.1");
	CHECK(f.joined[0].publicPort == 77);
	CHECK(f.joined[0].build == MMO_VERSION_STR);
	CHECK(f.joined[0].remoteAddress == "127.0.0.1");
	CHECK(f.joined[1].credentials.name == "NODE");
	CHECK(f.joined[1].sessionKey.getNumBytes() > 20);

	SendEmpty(*worker.client.GetSession(), 5);
	SendEmpty(*f.servers[1]->Find(100), 6);
	REQUIRE(f.RunUntil([&]() { return !f.received.empty() && !node.received.empty(); }));
	CHECK(f.received == std::vector<std::pair<uint64, uint8>>{ { 1, 5 } });
	CHECK(node.received == std::vector<uint8>{ 6 });
}

TEST_CASE("Whoever cannot prove its name stays outside", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Worker });
	f.Serve({ LinkKind::Node });
	Visitor visitor{ f, LinkKind::Node };

	SECTION("Wrong password")
	{
		visitor.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", "WRONG"));
	}
	SECTION("Unknown name")
	{
		visitor.client.Login("127.0.0.1", f.port.GetPort(), "STRANGER", HashOf("STRANGER", Password));
	}
	SECTION("The name of a worker")
	{
		visitor.client.Login("127.0.0.1", f.port.GetPort(), "WORKER", HashOf("WORKER", Password));
	}
	f.Pass(constants::OneSecond * 12);
	f.RunIdle();
	CHECK(visitor.ready.empty());
	CHECK(f.joined.empty());
	CHECK(visitor.lost == 0);
}

TEST_CASE("Servers of other versions are refused", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Worker });
	f.Serve({ LinkKind::Node });
	Stranger stranger{ f };

	SECTION("A world server from before the links")
	{
		stranger.connection->sendSinglePacket([](auth::OutgoingPacket& packet)
		{
			packet.Start(0);
			packet << io::write<uint8>(0) << io::write<uint8>(4) << io::write<uint8>(0) << io::write<uint16>(1) << io::write<uint32>(18) << io::write<uint32>(59)
				<< io::write_dynamic_range<uint8>(String("NODE"));
			packet.Finish();
		});
		REQUIRE(f.RunUntil([&]() { return stranger.lost == 1; }));
		CHECK(stranger.answers.empty());
	}

	SECTION("Another protocol")
	{
		const bool isAuth = GENERATE(true, false);
		const int32 difference = GENERATE(-1, 1);
		stranger.connection->sendSinglePacket([isAuth, difference](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::LogonChallenge);
			packet << io::write<uint8>(LinkKind::Node) << io::write<uint32>(auth::ProtocolVersion + (isAuth ? difference : 0))
				<< io::write<uint32>(game::ProtocolVersion + (isAuth ? 0 : difference)) << io::write_dynamic_range<uint8>(String("NODE"));
			packet.Finish();
		});
		REQUIRE(f.RunUntil([&]() { return stranger.lost == 1; }));
		CHECK(stranger.answers == std::vector<uint8>{ static_cast<uint8>(difference < 0 ? auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid) });
	}
	CHECK(f.joined.empty());
}

TEST_CASE("The hub lets in only as many as allowed", "[link_login]")
{
	LoginFixture f;
	LinkServer& server = f.Serve({ LinkKind::Node, {}, {}, std::numeric_limits<uint64>::max(), 1 });
	Visitor first{ f, LinkKind::Node };
	first.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.RunUntil([&]() { return !first.ready.empty(); }));

	Visitor second{ f, LinkKind::Node };
	second.client.Login("127.0.0.1", f.port.GetPort(), "NODE2", HashOf("NODE2", Password));
	f.Pass(constants::OneSecond * 3);
	CHECK(second.ready.empty());

	// A new process of the first one takes its place, and as soon as it leaves the second one gets in.
	Visitor successor{ f, LinkKind::Node };
	successor.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.RunUntil([&]() { return !successor.ready.empty(); }));
	CHECK(f.lost == std::vector<uint64>{ 1 });
	f.clients.erase(f.clients.begin());
	first.client.Stop();
	successor.client.Stop();
	REQUIRE(f.PassUntil([&]() { return !second.ready.empty(); }));
	CHECK(second.ready == std::vector<uint64>{ 3 });
	CHECK(server.GetCount() == 1);
}

TEST_CASE("Without secure random numbers nobody logs in", "[link_login]")
{
	LoginFixture f;
	const auto none = [](uint64&) { return false; };
	SECTION("At the hub")
	{
		CHECK_FALSE(f.Serve({ LinkKind::Node }, none).IsUsable());
		Visitor node{ f, LinkKind::Node };
		node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
		f.Pass(constants::OneSecond * 3);
		CHECK(node.ready.empty());
		CHECK(f.joined.empty());
	}
	SECTION("At the other side")
	{
		CHECK(f.Serve({ LinkKind::Node }).IsUsable());
		Visitor node{ f, LinkKind::Node, none };
		node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
		f.Pass(constants::OneSecond * 3);
		CHECK(node.ready.empty());
		CHECK(f.joined.empty());
	}
}

TEST_CASE("Each side learns at once that the other one has left", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node });
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.RunUntil([&]() { return !node.ready.empty(); }));

	SECTION("The hub")
	{
		SendEmpty(*f.servers[0]->Find(1), 9);
		f.servers[0]->Stop();
		f.Pass(500);
		CHECK(node.received == std::vector<uint8>{ 9 });
		CHECK(node.lost == 1);
		CHECK(node.replaced == 1);
		CHECK(node.client.GetSession() == nullptr);
		CHECK(f.lost.empty());

		// It logs in at the next one, which does not replace anything again.
		f.servers.clear();
		f.Serve({ LinkKind::Node });
		REQUIRE(f.PassUntil([&]() { return node.ready.size() == 2; }));
		CHECK(node.replaced == 1);
		CHECK(node.lost == 1);
	}
	SECTION("The hub, and whoever hears of it stops")
	{
		node.client.lost.connect([&node]() { node.client.Stop(); });
		f.servers[0]->Stop();
		f.Pass(500);
		CHECK(node.lost == 1);
		CHECK(node.replaced == 0);
	}
	SECTION("The hub, and whoever hears of it logs in elsewhere")
	{
		const uint16 port = f.port.GetPort();
		node.client.lost.connect([&node, port]() { node.client.Login("127.0.0.1", port, "NODE2", HashOf("NODE2", Password)); });
		f.servers[0]->Stop();
		f.Pass(500);
		CHECK(node.lost == 1);
		CHECK(node.replaced == 0);
	}
	SECTION("The one who logged in")
	{
		SendEmpty(*node.client.GetSession(), 9);
		node.client.Stop();
		f.Pass(500);
		CHECK(f.received == std::vector<std::pair<uint64, uint8>>{ { 1, 9 } });
		CHECK(f.lost == std::vector<uint64>{ 1 });
		CHECK(node.lost == 0);
	}
}

TEST_CASE("A lost hub is tried again every second", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node });
	Wire wire{ f.io, f.port.GetPort() };
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", wire.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.PassUntil([&]() { return !node.ready.empty(); }));
	CHECK(node.client.IsConnected());

	wire.SetBroken(true);
	f.RunIdle();
	CHECK_FALSE(node.client.IsConnected());
	f.Pass(constants::OneSecond * 6);
	CHECK(node.lost == 1);
	const uint32 attempts = wire.attempts;
	f.PassSeconds(20);
	CHECK(wire.attempts >= attempts + 15);
	CHECK(wire.attempts <= attempts + 21);
	CHECK(node.lost == 1);
	CHECK(node.replaced == 0);
	CHECK(node.ready.size() == 1);

	SECTION("The one that comes back has given this process up")
	{
		wire.SetBroken(false);
		REQUIRE(f.PassUntil([&]() { return node.ready.size() == 2; }));
		CHECK(node.ready == std::vector<uint64>{ 1, 2 });
		CHECK(node.lost == 1);
		CHECK(node.replaced == 1);
		CHECK(node.client.IsConnected());

		// The new link is one like the first.
		SendEmpty(*node.client.GetSession(), 9);
		REQUIRE(f.RunUntil([&]() { return !f.received.empty(); }));
		wire.SetBroken(true);
		f.Pass(constants::OneSecond * 7);
		CHECK(node.lost == 2);
	}
	SECTION("Whoever stops when there is another one does not log in at it")
	{
		node.client.replaced.connect([&node]() { node.client.Stop(); });
		wire.SetBroken(false);
		REQUIRE(f.PassUntil([&]() { return node.replaced == 1; }));
		f.Pass(constants::OneSecond * 5);
		CHECK(f.joined.size() == 1);
		CHECK(node.ready.size() == 1);
	}
	SECTION("Stopping ends the attempts")
	{
		node.client.Stop();
		const uint32 before = wire.attempts;
		f.Pass(constants::OneSecond * 5);
		CHECK(wire.attempts == before);
	}
	wire.Stop();
}

TEST_CASE("A hub that takes connections but says nothing is tried again", "[link_login]")
{
	LoginFixture f;
	// Nobody accepts here. The operating system does, as for a hub that hangs.
	asio::ip::tcp::acceptor silent{ f.io, asio::ip::tcp::endpoint(Loopback, 0) };
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", silent.local_endpoint().port(), "NODE", HashOf("NODE", Password));

	silent.non_blocking(true);
	std::vector<asio::ip::tcp::socket> open;
	const auto countConnections = [&]()
	{
		int32 count = 0;
		for (;;)
		{
			asio::ip::tcp::socket socket{ f.io };
			asio::error_code error;
			silent.accept(socket, error);
			if (error)
			{
				return count;
			}
			open.push_back(std::move(socket));
			++count;
		}
	};
	REQUIRE(f.RunUntil([&]() { return countConnections() == 1; }));
	f.Pass(LinkSession::SilenceLimit - constants::OneSecond);
	CHECK(countConnections() == 0);
	f.Pass(constants::OneSecond * 2);
	CHECK(f.RunUntil([&]() { return countConnections() == 1; }));
}

TEST_CASE("Whoever gave up a hub begins anew, even if the hub still waits", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node });
	Wire wire{ f.io, f.port.GetPort() };
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", wire.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.PassUntil([&]() { return !node.ready.empty(); }));
	SendEmpty(*node.client.GetSession(), 9);
	REQUIRE(f.RunUntil([&]() { return f.received.size() == 1; }));

	// The hub does not notice that the connection is gone.
	wire.RefuseNew();
	wire.CutForWorker();
	f.Pass(constants::OneSecond * 6);
	REQUIRE(node.lost == 1);
	REQUIRE(f.lost.empty());

	wire.SetBroken(false);
	REQUIRE(f.PassUntil([&]() { return node.ready.size() == 2; }));
	CHECK(node.ready == std::vector<uint64>{ 1, 2 });
	CHECK(node.replaced == 1);
	CHECK(f.lost == std::vector<uint64>{ 1 });
	SendEmpty(*node.client.GetSession(), 8);
	REQUIRE(f.RunUntil([&]() { return f.received.size() == 2; }));
	CHECK(f.received.back() == std::pair<uint64, uint8>{ 2, 8 });
	wire.Stop();
}

TEST_CASE("The address of a connection that has broken off is empty", "[link_login]")
{
	asio::io_service io;
	const auto connection = auth::Connection::create(io, nullptr);
	CHECK(GetRemoteAddressText(*connection).empty());
}

TEST_CASE("Another hub takes over whom the last one knew", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node, {}, { 5 } });
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password), "10.0.0.1", 77);
	REQUIRE(f.RunUntil([&]() { return !node.ready.empty(); }));
	SendEmpty(*node.client.GetSession(), 1);
	SendEmpty(*f.servers[0]->Find(5), 2);
	REQUIRE(f.RunUntil([&]() { return f.received.size() == 1 && node.received.size() == 1; }));

	const auto checkAdopted = [&](const size_t times)
	{
		REQUIRE(f.PassUntil([&]() { return node.adopted.size() == times; }));
		CHECK(node.adopted == std::vector<uint64>(times, 5));
		CHECK(node.ready == std::vector<uint64>{ 5 });
		CHECK(node.lost == static_cast<int32>(times));
		CHECK(node.replaced == 0);
		REQUIRE(f.adopted.size() == times);
		CHECK(f.adopted.back().number == 5);
		CHECK(f.adopted.back().publicAddress == "10.0.0.1");
		CHECK(f.adopted.back().publicPort == 77);
		CHECK(f.adopted.back().credentials.name == "NODE");
		CHECK(f.joined.size() == 1);

		// A link like the first one, in both directions.
		f.received.clear();
		node.received.clear();
		SendEmpty(*node.client.GetSession(), 7);
		SendEmpty(*f.servers[0]->Find(5), 8);
		REQUIRE(f.RunUntil([&]() { return !f.received.empty() && !node.received.empty(); }));
		CHECK(f.received == std::vector<std::pair<uint64, uint8>>{ { 5, 7 } });
		CHECK(node.received == std::vector<uint8>{ 8 });
	};

	SECTION("The last one is not given up yet")
	{
		f.ReplaceHub({ { "NODE", 5 } });
		f.RunIdle();
		CHECK(node.lost == 0);
		SendEmpty(*node.client.GetSession(), 3);
		checkAdopted(1);
	}
	SECTION("The last one was given up long ago")
	{
		f.servers[0]->Stop(false);
		f.Pass(constants::OneSecond * 40);
		REQUIRE(node.lost == 1);
		f.ReplaceHub({ { "NODE", 5 } });
		checkAdopted(1);
	}
	SECTION("The next one dies as well")
	{
		f.ReplaceHub({ { "NODE", 5 } });
		checkAdopted(1);
		f.ReplaceHub({ { "NODE", 5 } });
		checkAdopted(2);
	}
	SECTION("All numbers are used up")
	{
		f.ReplaceHub({ { "NODE", 5 } }, 50, 49);
		checkAdopted(1);
	}
	SECTION("New numbers begin behind the last ones")
	{
		f.ReplaceHub({ { "NODE", 5 } });
		checkAdopted(1);
		Visitor other{ f, LinkKind::Node };
		other.client.Login("127.0.0.1", f.port.GetPort(), "NODE2", HashOf("NODE2", Password));
		REQUIRE(f.PassUntil([&]() { return !other.ready.empty(); }));
		CHECK(other.ready == std::vector<uint64>{ 50 });
	}
}

TEST_CASE("Another hub refuses whom it does not know", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node, {}, { 5 } });
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.RunUntil([&]() { return !node.ready.empty(); }));
	uint64 expected = 50;

	SECTION("Another number") { f.ReplaceHub({ { "NODE", 6 } }); }
	SECTION("Another name") { f.ReplaceHub({ { "NODE2", 5 } }); }
	SECTION("Somebody has the number already")
	{
		f.ReplaceHub({ { "NODE", 5 } }, 5);
		Visitor other{ f, LinkKind::Node };
		other.client.Login("127.0.0.1", f.port.GetPort(), "NODE2", HashOf("NODE2", Password));
		REQUIRE(f.RunUntil([&]() { return !other.ready.empty(); }));
		REQUIRE(other.ready == std::vector<uint64>{ 5 });
		REQUIRE(f.PassUntil([&]() { return node.replaced == 1; }));
		CHECK(f.servers[0]->FindMember(5)->credentials.name == "NODE2");
		CHECK(f.lost.empty());
		f.clients.pop_back();
		expected = 6;
	}
	SECTION("A new process has the name already")
	{
		f.ReplaceHub({ { "NODE", 5 } });
		Visitor successor{ f, LinkKind::Node };
		successor.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
		REQUIRE(f.RunUntil([&]() { return !successor.ready.empty(); }));
		node.client.replaced.connect([&node]() { node.client.Stop(); });
		REQUIRE(f.PassUntil([&]() { return node.replaced == 1; }));
		CHECK(f.lost.empty());
		CHECK(f.adopted.empty());
		return;
	}
	REQUIRE(f.PassUntil([&]() { return node.ready.size() == 2; }));
	CHECK(node.ready == std::vector<uint64>{ 5, expected });
	CHECK(node.lost == 1);
	CHECK(node.replaced == 1);
	CHECK(node.adopted.empty());
	CHECK(f.adopted.empty());
}

TEST_CASE("The hub that gave somebody up does not take it over", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node, {}, { 5, [](const String&, uint64) { return true; } } });
	Wire wire{ f.io, f.port.GetPort() };
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", wire.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.PassUntil([&]() { return !node.ready.empty(); }));
	wire.SetBroken(true);
	f.Pass(constants::OneSecond * 40);
	REQUIRE(f.lost == std::vector<uint64>{ 5 });
	wire.SetBroken(false);
	REQUIRE(f.PassUntil([&]() { return node.ready.size() == 2; }));
	CHECK(node.replaced == 1);
	CHECK(node.adopted.empty());
	wire.Stop();
}

TEST_CASE("Somebody is taken over even if it does not hear of it at first", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node, {}, { 5 } });
	Wire wire{ f.io, f.port.GetPort() };
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", wire.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.PassUntil([&]() { return !node.ready.empty(); }));

	// The hub speaks to it at once, and the connection breaks before anything arrives.
	LinkServer& next = f.ReplaceHub({ { "NODE", 5 } });
	next.adopted.connect([&](const LinkMember& member)
	{
		SendEmpty(*next.Find(member.number), 4);
		SendEmpty(*next.Find(member.number), 5);
		wire.Cut();
	});
	REQUIRE(f.PassUntil([&]() { return node.received.size() == 2; }));
	CHECK(node.received == std::vector<uint8>{ 4, 5 });
	CHECK(node.adopted == std::vector<uint64>{ 5 });
	CHECK(node.replaced == 0);
	CHECK(f.adopted.size() == 1);
	CHECK(f.lost.empty());
	wire.Stop();
}

TEST_CASE("Whoever hears that the hub is lost may refuse the next one", "[link_login]")
{
	LoginFixture f;
	f.Serve({ LinkKind::Node, {}, { 5 } });
	Visitor node{ f, LinkKind::Node };
	node.client.Login("127.0.0.1", f.port.GetPort(), "NODE", HashOf("NODE", Password));
	REQUIRE(f.RunUntil([&]() { return !node.ready.empty(); }));
	node.client.lost.connect([&node]() { node.client.Stop(); });
	f.ReplaceHub({ { "NODE", 5 } });
	f.Pass(constants::OneSecond * 5);
	CHECK(node.lost == 1);
	CHECK(node.adopted.empty());
	CHECK(node.replaced == 0);
}

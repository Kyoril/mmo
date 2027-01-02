// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The node's side of the direct connection, over real local sockets and with clients that do not
// always behave.

#include "catch.hpp"

#include "world_server/player_server.h"
#include "binary_io/vector_sink.h"

#include "asio/write.hpp"

#include <chrono>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <thread>

using namespace mmo;

namespace
{
	using Milliseconds = std::chrono::milliseconds;

	class TestHost final : public IPlayerServerHost
	{
	public:
		std::map<uint64, TicketInfo> tickets;
		std::vector<uint64> ready;
		std::vector<std::pair<uint16, std::vector<uint8>>> packets;
		std::vector<std::pair<uint64, ClientLossReason>> lost;

		/// What a packet of the client leads to.
		std::function<void()> reaction;

		std::optional<TicketInfo> FindTicket(const uint64 ticketId) override
		{
			const auto it = tickets.find(ticketId);
			return it == tickets.end() ? std::nullopt : std::optional(it->second);
		}

		void OnClientReady(const uint64 characterGuid) override
		{
			ready.push_back(characterGuid);
			std::erase_if(tickets, [characterGuid](const auto& entry) { return entry.second.characterGuid == characterGuid; });
		}

		void OnClientPacket(uint64, const uint16 opCode, std::vector<uint8>& body) override
		{
			packets.emplace_back(opCode, body);
			if (reaction)
			{
				reaction();
			}
		}

		void OnClientLost(const uint64 characterGuid, const ClientLossReason reason) override
		{
			lost.emplace_back(characterGuid, reason);
		}

		using Waiting = std::pair<uint64, uint64>;
		std::vector<Waiting> waiting;
		std::vector<Waiting> waitingLost;

		void OnWaitingClientReady(const uint64 characterGuid, const uint64 ticketId) override
		{
			waiting.emplace_back(characterGuid, ticketId);
		}

		void OnWaitingClientLost(const uint64 characterGuid, const uint64 ticketId) override
		{
			waitingLost.emplace_back(characterGuid, ticketId);
		}
	};

	/// A client that does what the test tells it.
	class TestClient final : public game::IConnectionListener
	{
	public:
		std::shared_ptr<game::Connection> connection;
		game::NodeKey key {};
		uint64 ticketId { 0 };
		bool shouldProve { true };
		bool isReady { false };
		bool isLost { false };
		std::vector<uint16> received;

		~TestClient() override
		{
			connection->resetListener();
			connection->Abort();
		}

		void Send(const uint16 opCode, const size_t bodySize = 0) const
		{
			const std::vector<char> body(bodySize, 'x');
			connection->sendSinglePacket([&](game::OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet << io::write_range(body);
				packet.Finish();
			});
		}

		void connectionLost() override { isLost = true; }
		void connectionMalformedPacket() override { isLost = true; }

		PacketParseResult connectionPacketReceived(game::IncomingPacket& packet) override
		{
			if (packet.GetId() == game::realm_client_packet::NodeChallenge)
			{
				REQUIRE((packet >> io::read_range(m_nodeNonce)));
				if (shouldProve)
				{
					connection->sendSinglePacket([this](game::OutgoingPacket& outPacket)
					{
						outPacket.Start(game::client_realm_packet::NodeProof);
						outPacket << io::write<uint64>(ticketId) << io::write_range(m_clientNonce)
							<< io::write_range(game::ComputeClientProof(key, m_nodeNonce, m_clientNonce));
						outPacket.Finish();
					});
				}
			}
			else if (packet.GetId() == game::realm_client_packet::NodeProof)
			{
				game::NodeKey proof;
				REQUIRE((packet >> io::read_range(proof)));
				CHECK(proof == game::ComputeNodeProof(key, m_nodeNonce, m_clientNonce));
				game::NodeKey cipherKey = game::DeriveCipherKey(key, m_nodeNonce, m_clientNonce);
				connection->GetCrypt().SetKey(cipherKey.data(), cipherKey.size());
				connection->GetCrypt().Init();
				isReady = true;
			}
			else
			{
				received.push_back(packet.GetId());
			}
			return PacketParseResult::Pass;
		}

	private:
		game::NodeNonce m_nodeNonce {};
		game::NodeNonce m_clientNonce { 1, 2, 3 };
	};

	uint16 FindFreePort()
	{
		asio::io_service ioService;
		const asio::ip::tcp::acceptor acceptor(ioService, asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0));
		return acceptor.local_endpoint().port();
	}

	struct Fixture
	{
		asio::io_service ioService;
		TestHost host;
		uint16 port { FindFreePort() };
		PlayerServer server;

		explicit Fixture(PlayerServerLimits limits = {})
			: server(ioService, host, limits)
		{
			REQUIRE(server.Start(port, asio::ip::address_v4::loopback()));
		}

		/// Runs the loop until the condition holds. The limit is generous: 90 ticks of 10 ms take 1.4 s on an idle Windows
		/// machine and more than 3 s next to a big build.
		template<class Predicate>
		bool Pump(Predicate predicate, const Milliseconds timeout = Milliseconds(20000))
		{
			const auto deadline = std::chrono::steady_clock::now() + timeout;
			while (!predicate() && std::chrono::steady_clock::now() < deadline)
			{
				ioService.run_for(Milliseconds(2));
				ioService.restart();
			}
			return predicate();
		}

		void Wait(const Milliseconds time)
		{
			Pump([]() { return false; }, time);
		}

		void AddTicket(const uint64 ticketId, const uint64 characterGuid, const uint8 gmLevel = 0)
		{
			host.tickets[ticketId] = { characterGuid, gmLevel, KeyOf(ticketId) };
		}

		static game::NodeKey KeyOf(const uint64 ticketId)
		{
			game::NodeKey key;
			key.fill(static_cast<uint8>(ticketId));
			return key;
		}

		std::unique_ptr<TestClient> Connect(const uint64 ticketId, const bool shouldProve = true)
		{
			auto client = std::make_unique<TestClient>();
			client->ticketId = ticketId;
			client->key = KeyOf(ticketId);
			client->shouldProve = shouldProve;
			client->connection = game::Connection::Create(ioService, client.get());
			client->connection->getSocket().connect(asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), port));
			client->connection->startReceiving();
			return client;
		}

		std::unique_ptr<TestClient> Enter(const uint64 characterGuid, const uint8 gmLevel = 0)
		{
			AddTicket(characterGuid, characterGuid, gmLevel);
			std::unique_ptr<TestClient> client = Connect(characterGuid);
			REQUIRE(Pump([&client]() { return client->isReady; }));
			return client;
		}

		/// Connects a client ahead of its character.
		std::unique_ptr<TestClient> Reserve(const uint64 ticketId, const uint64 characterGuid)
		{
			AddTicket(ticketId, characterGuid);
			host.tickets[ticketId].isReservation = true;
			std::unique_ptr<TestClient> client = Connect(ticketId);
			REQUIRE(Pump([&client]() { return client->isReady; }));
			REQUIRE_FALSE(host.waiting.empty());
			REQUIRE(host.waiting.back() == TestHost::Waiting(characterGuid, ticketId));
			return client;
		}

		void SendToClient(const uint64 characterGuid, const uint16 opCode, const size_t bodySize = 0)
		{
			std::vector<char> buffer;
			io::VectorSink sink(buffer);
			game::OutgoingPacket packet(sink);
			packet.Start(opCode);
			packet << io::write_range(std::vector<char>(bodySize, 'y'));
			packet.Finish();
			server.Send(characterGuid, buffer);
		}
	};

	PlayerServerLimits FastLimits()
	{
		PlayerServerLimits limits;
		limits.tickInterval = Milliseconds(10);
		return limits;
	}
}

TEST_CASE("Packets flow both ways after the proof", "[player_server]")
{
	Fixture f;
	const auto client = f.Enter(7);
	CHECK(f.host.ready == std::vector<uint64>{ 7 });
	CHECK(f.server.IsConnected(7));

	client->Send(game::client_realm_packet::CastSpell, 5);
	client->Send(game::client_realm_packet::KeepAlive);
	client->Send(game::client_realm_packet::MoveHeartBeat);
	REQUIRE(f.Pump([&f]() { return f.host.packets.size() == 2; }));
	CHECK(f.host.packets[0].first == game::client_realm_packet::CastSpell);
	CHECK(f.host.packets[0].second == std::vector<uint8>(5, 'x'));
	CHECK(f.host.packets[1].first == game::client_realm_packet::MoveHeartBeat);

	f.SendToClient(7, game::realm_client_packet::SpellGo);
	f.SendToClient(8, game::realm_client_packet::SpellStart);
	f.SendToClient(7, game::realm_client_packet::UpdateObject, 100000);
	REQUIRE(f.Pump([&client]() { return client->received.size() == 2; }));
	CHECK(client->received == std::vector<uint16>{ game::realm_client_packet::SpellGo, game::realm_client_packet::UpdateObject });
}

TEST_CASE("Packets to a client are collected and go out together", "[player_server]")
{
	PlayerServerLimits limits;
	limits.sendInterval = std::chrono::hours(1);
	Fixture f(limits);
	const auto client = f.Enter(7);
	f.SendToClient(7, game::realm_client_packet::SpellGo);
	f.SendToClient(7, game::realm_client_packet::UpdateObject, 10);
	f.Wait(Milliseconds(50));
	CHECK(client->received.empty());

	// Whoever is sent away does not wait for the rest of the hour, and gets everything in order.
	f.server.Farewell(7);
	REQUIRE(f.Pump([&client]() { return client->isLost; }));
	CHECK(client->received == std::vector<uint16>{ game::realm_client_packet::SpellGo,
		game::realm_client_packet::UpdateObject, game::realm_client_packet::NodeFarewell });
}

TEST_CASE("Every client gets its packets, round after round", "[player_server]")
{
	Fixture f;
	const auto first = f.Enter(7);
	const auto second = f.Enter(8);
	for (size_t round = 1; round <= 3; ++round)
	{
		f.SendToClient(7, game::realm_client_packet::SpellGo);
		f.SendToClient(8, game::realm_client_packet::SpellGo);
		REQUIRE(f.Pump([&]() { return first->received.size() == round && second->received.size() == round; }));
	}
}

TEST_CASE("A client that leaves with packets waiting for it does not hold up the others", "[player_server]")
{
	Fixture f;
	const auto leaving = f.Enter(7);
	const auto staying = f.Enter(8);
	f.SendToClient(7, game::realm_client_packet::SpellGo);
	f.SendToClient(8, game::realm_client_packet::SpellGo);
	leaving->connection->Abort();
	REQUIRE(f.Pump([&]() { return f.host.lost.size() == 1 && staying->received.size() == 1; }));
}

TEST_CASE("A wrong proof ends the connection but not the ticket", "[player_server]")
{
	Fixture f;
	f.AddTicket(5, 7);

	const auto impostor = f.Connect(5);
	impostor->key.fill(99);
	REQUIRE(f.Pump([&impostor]() { return impostor->isLost; }));
	CHECK(f.host.ready.empty());
	CHECK(f.host.lost.empty());

	const auto client = f.Connect(5);
	CHECK(f.Pump([&client]() { return client->isReady; }));
	CHECK(f.host.ready == std::vector<uint64>{ 7 });
}

TEST_CASE("Unknown and used tickets are refused", "[player_server]")
{
	Fixture f;
	const auto client = f.Enter(7);
	const auto again = f.Connect(7);
	const auto unknown = f.Connect(1234);
	CHECK(f.Pump([&]() { return again->isLost && unknown->isLost; }));
	CHECK(f.server.IsConnected(7));
	CHECK_FALSE(client->isLost);
}

TEST_CASE("Before the proof only the proof is accepted", "[player_server]")
{
	Fixture f;
	const auto client = f.Connect(5, false);
	f.Wait(Milliseconds(30));

	SECTION("other packets")
	{
		client->Send(game::client_realm_packet::MoveHeartBeat);
	}

	SECTION("large packets")
	{
		// The header is enough.
		const uint16 opCode = game::client_realm_packet::NodeProof;
		const uint32 size = 1025;
		std::vector<char> header(6);
		std::memcpy(header.data(), &opCode, 2);
		std::memcpy(header.data() + 2, &size, 4);
		asio::write(client->connection->getSocket(), asio::buffer(header));
	}

	CHECK(f.Pump([&client]() { return client->isLost; }));
	CHECK(f.host.packets.empty());
	CHECK(f.host.lost.empty());
}

TEST_CASE("A client that never proves itself is closed", "[player_server]")
{
	Fixture f(FastLimits());
	const auto client = f.Connect(5, false);
	CHECK(f.Pump([&client]() { return client->isLost; }, Milliseconds(1000)));
	CHECK(f.host.lost.empty());
}

TEST_CASE("One address cannot take all places for unfinished connections", "[player_server]")
{
	Fixture f;
	std::vector<std::unique_ptr<TestClient>> clients;
	for (int i = 0; i < 16; ++i)
	{
		clients.push_back(f.Connect(5, false));
	}
	f.Wait(Milliseconds(100));
	for (const auto& client : clients)
	{
		CHECK_FALSE(client->isLost);
	}

	const auto refused = f.Connect(5, false);
	CHECK(f.Pump([&refused]() { return refused->isLost; }));

	// Players that are in do not count, and a place is free again once somebody leaves.
	clients.pop_back();
	f.Wait(Milliseconds(100));
	const auto first = f.Enter(1);
	const auto second = f.Enter(2);
	CHECK_FALSE(first->isLost);
}

TEST_CASE("Packets a client may not send never reach the world", "[player_server]")
{
	Fixture f;
	const auto client = f.Enter(7);
	client->Send(game::client_realm_packet::CheatKill);
	client->Send(game::client_realm_packet::CheatGodmode);
	client->Send(game::client_realm_packet::ChatMessage);
	client->Send(game::client_realm_packet::NodeProof);
	client->Send(60000);
	client->Send(game::client_realm_packet::MoveStop);
	REQUIRE(f.Pump([&f]() { return !f.host.packets.empty(); }));
	CHECK(f.host.packets.size() == 1);
	CHECK(f.host.packets[0].first == game::client_realm_packet::MoveStop);
	CHECK_FALSE(client->isLost);

	const auto gm = f.Enter(8, 1);
	gm->Send(game::client_realm_packet::CheatKill);
	gm->Send(game::client_realm_packet::CheatAddItem);
	gm->Send(game::client_realm_packet::CheatGodmode);
	gm->Send(game::client_realm_packet::MoveStop);
	REQUIRE(f.Pump([&f]() { return f.host.packets.size() == 3; }));
	CHECK(f.host.packets[1].first == game::client_realm_packet::CheatKill);
	CHECK(f.host.packets[2].first == game::client_realm_packet::MoveStop);
}

TEST_CASE("The node learns why a client is gone", "[player_server]")
{
	Fixture f;
	const auto client = f.Enter(7);
	ClientLossReason expected = ClientLossReason::Violation;

	SECTION("the network")
	{
		client->connection->Abort();
		expected = ClientLossReason::ConnectionLost;
	}

	SECTION("too many packets")
	{
		for (int i = 0; i < 1000; ++i)
		{
			client->Send(game::client_realm_packet::MoveHeartBeat);
		}
	}

	SECTION("a packet that is too large")
	{
		client->Send(game::client_realm_packet::MoveHeartBeat, 64 * 1024 + 1);
	}

	REQUIRE(f.Pump([&f]() { return !f.host.lost.empty(); }));
	f.Wait(Milliseconds(50));
	REQUIRE(f.host.lost.size() == 1);
	CHECK(f.host.lost[0] == std::make_pair(uint64(7), expected));
	CHECK_FALSE(f.server.IsConnected(7));
}

TEST_CASE("A client that does not read is disconnected before it uses up the memory", "[player_server]")
{
	Fixture f;
	f.AddTicket(7, 7);

	// Handshake by hand, so that nothing reads from the socket afterwards.
	asio::ip::tcp::socket socket(f.ioService);
	socket.connect(asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), f.port));
	f.Wait(Milliseconds(50));
	std::array<uint8, 38> challenge;
	asio::read(socket, asio::buffer(challenge));
	game::NodeNonce nodeNonce;
	std::copy(challenge.begin() + 6, challenge.end(), nodeNonce.begin());
	const game::NodeNonce clientNonce {};
	Buffer buffer;
	io::StringSink sink(buffer);
	game::OutgoingPacket packet(sink);
	packet.Start(game::client_realm_packet::NodeProof);
	packet << io::write<uint64>(7) << io::write_range(clientNonce)
		<< io::write_range(game::ComputeClientProof(Fixture::KeyOf(7), nodeNonce, clientNonce));
	packet.Finish();
	asio::write(socket, asio::buffer(buffer));
	REQUIRE(f.Pump([&f]() { return f.server.IsConnected(7); }));

	SECTION("a burst just below the limit is fine")
	{
		f.SendToClient(7, game::realm_client_packet::UpdateObject, 8 * 1024 * 1024 - 1000);
		f.Wait(Milliseconds(100));
		CHECK(f.host.lost.empty());
		CHECK(f.server.IsConnected(7));
	}

	SECTION("more is not")
	{
		for (int i = 0; i < 20; ++i)
		{
			f.SendToClient(7, game::realm_client_packet::UpdateObject, 1024 * 1024);
		}
		REQUIRE(f.Pump([&f]() { return !f.host.lost.empty(); }));
		CHECK(f.host.lost.size() == 1);
		CHECK(f.host.lost[0].second == ClientLossReason::Violation);
	}
}

TEST_CASE("Silence ends a connection, a keepalive does not", "[player_server]")
{
	Fixture f(FastLimits());
	const auto silent = f.Enter(7);
	const auto alive = f.Enter(8);

	// 90 ticks of 10 ms, which take a good deal longer on a busy computer.
	const auto deadline = std::chrono::steady_clock::now() + Milliseconds(20000);
	while (f.host.lost.empty() && std::chrono::steady_clock::now() < deadline)
	{
		alive->Send(game::client_realm_packet::KeepAlive);
		f.Wait(Milliseconds(50));
	}
	REQUIRE(f.host.lost.size() == 1);
	CHECK(f.host.lost[0] == std::make_pair(uint64(7), ClientLossReason::ConnectionLost));
	CHECK(silent->isLost);
	CHECK(f.server.IsConnected(8));
}

TEST_CASE("A farewell arrives after everything that was sent before", "[player_server]")
{
	Fixture f;
	const auto client = f.Enter(7);
	f.SendToClient(7, game::realm_client_packet::UpdateObject, 500000);
	f.SendToClient(7, game::realm_client_packet::TransferPending);
	f.server.Farewell(7);
	CHECK_FALSE(f.server.IsConnected(7));
	f.SendToClient(7, game::realm_client_packet::SpellGo);

	REQUIRE(f.Pump([&client]() { return client->isLost; }));
	CHECK(client->received == std::vector<uint16>{ game::realm_client_packet::UpdateObject,
		game::realm_client_packet::TransferPending, game::realm_client_packet::NodeFarewell });
	CHECK(f.host.lost.empty());
}

TEST_CASE("A farewell that answers a packet of the client arrives as well", "[player_server]")
{
	Fixture f;
	const auto client = f.Enter(7);
	f.host.reaction = [&f]()
	{
		f.SendToClient(7, game::realm_client_packet::UpdateObject, 500000);
		f.SendToClient(7, game::realm_client_packet::TransferPending);
		f.server.Farewell(7);
	};
	client->Send(game::client_realm_packet::AreaTriggerTriggered);
	client->Send(game::client_realm_packet::MoveStop);

	REQUIRE(f.Pump([&client]() { return client->isLost; }));
	CHECK(client->received == std::vector<uint16>{ game::realm_client_packet::UpdateObject,
		game::realm_client_packet::TransferPending, game::realm_client_packet::NodeFarewell });
	CHECK(f.host.packets.size() == 1);
	CHECK(f.host.lost.empty());
}

TEST_CASE("Stopping closes everything without a report", "[player_server]")
{
	PlayerServerLimits limits;
	limits.sendInterval = std::chrono::hours(1);
	Fixture f(limits);
	const auto client = f.Enter(7);
	const auto unfinished = f.Connect(5, false);
	f.Wait(Milliseconds(30));
	f.SendToClient(7, game::realm_client_packet::SpellGo);
	f.server.Stop();
	CHECK(f.Pump([&]() { return client->isLost && unfinished->isLost; }));
	CHECK(f.host.lost.empty());

	// Nothing of the server keeps the io service busy.
	f.ioService.restart();
	f.ioService.run_for(Milliseconds(2000));
	CHECK(f.ioService.stopped());
}

TEST_CASE("Stopping ends the tick even if it is due already", "[player_server]")
{
	Fixture f(FastLimits());
	asio::steady_timer stop(f.ioService, Milliseconds(1));
	stop.async_wait([&f](const asio::error_code&) { f.server.Stop(); });

	// Both timers run out while this handler works, so the tick can no longer be cancelled when the server stops.
	asio::post(f.ioService, []() { std::this_thread::sleep_for(Milliseconds(50)); });

	f.ioService.run_for(Milliseconds(2000));
	CHECK(f.ioService.stopped());
}

TEST_CASE("Random and cut-off input ends connections only", "[player_server]")
{
	Fixture f;
	std::mt19937 random(12345);
	const auto player = f.Enter(7);

	for (int i = 0; i < 10000; ++i)
	{
		std::vector<char> data(random() % 80);
		for (char& byte : data)
		{
			byte = static_cast<char>(random());
		}
		if (data.size() >= 6 && i % 2 == 0)
		{
			// A proof with a believable header and random or missing content.
			const uint16 opCode = game::client_realm_packet::NodeProof;
			const uint32 size = random() % 80;
			std::memcpy(data.data(), &opCode, 2);
			std::memcpy(data.data() + 2, &size, 4);
		}

		asio::ip::tcp::socket socket(f.ioService);
		asio::error_code error;
		socket.connect(asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), f.port), error);
		asio::write(socket, asio::buffer(data), error);
		f.ioService.poll();
		f.ioService.restart();
	}

	f.host.packets.clear();
	player->Send(game::client_realm_packet::MoveStop);
	CHECK(f.Pump([&f]() { return f.host.packets.size() == 1; }));
	CHECK(f.host.ready == std::vector<uint64>{ 7 });
}

TEST_CASE("A waiting client does not disturb the character that still plays on this node", "[player_server][shard_change]")
{
	Fixture f;
	const auto playing = f.Enter(7);
	const auto waiting = f.Reserve(100, 7);
	CHECK(f.host.ready == std::vector<uint64>{ 7 });

	f.SendToClient(7, game::realm_client_packet::SpellGo);
	playing->Send(game::client_realm_packet::MoveHeartBeat);
	waiting->Send(game::client_realm_packet::KeepAlive);
	REQUIRE(f.Pump([&]() { return playing->received.size() == 1 && f.host.packets.size() == 1; }));
	f.Wait(Milliseconds(30));
	CHECK(waiting->received.empty());
	CHECK_FALSE(waiting->isLost);

	// The change: the old connection ends, the waiting one takes over.
	f.server.Farewell(7);
	REQUIRE(f.server.Activate(7, 100));
	f.SendToClient(7, game::realm_client_packet::UpdateObject);
	waiting->Send(game::client_realm_packet::MoveStop);
	REQUIRE(f.Pump([&]() { return waiting->received.size() == 1 && f.host.packets.size() == 2 && playing->isLost; }));
	CHECK(waiting->received[0] == game::realm_client_packet::UpdateObject);
	CHECK(f.host.lost.empty());
	CHECK(f.host.waitingLost.empty());

	// From now on it is a connection like any other.
	waiting->connection->Abort();
	REQUIRE(f.Pump([&f]() { return !f.host.lost.empty(); }));
	CHECK(f.host.waitingLost.empty());
	CHECK_FALSE(f.server.IsConnected(7));
}

TEST_CASE("A waiting client may send nothing but keepalives", "[player_server][shard_change]")
{
	Fixture f;
	const auto waiting = f.Reserve(100, 7);
	waiting->Send(game::client_realm_packet::MoveHeartBeat);
	REQUIRE(f.Pump([&]() { return waiting->isLost && !f.host.waitingLost.empty(); }));
	CHECK(f.host.waitingLost == std::vector<TestHost::Waiting>{ { 7, 100 } });
	CHECK(f.host.packets.empty());
	CHECK(f.host.lost.empty());
	CHECK_FALSE(f.server.Activate(7, 100));
}

TEST_CASE("Only the client with the right ticket is activated", "[player_server][shard_change]")
{
	Fixture f;
	const auto waiting = f.Reserve(100, 7);
	CHECK_FALSE(f.server.Activate(7, 101));
	CHECK_FALSE(f.server.Activate(8, 100));
	CHECK_FALSE(f.server.IsConnected(7));

	// The same ticket is good for one connection.
	const auto second = f.Connect(100);
	REQUIRE(f.Pump([&second]() { return second->isLost; }));
	CHECK(f.host.waiting.size() == 1);
	CHECK(f.server.Activate(7, 100));
	CHECK(f.server.IsConnected(7));
	CHECK_FALSE(f.server.Activate(7, 100));
}

TEST_CASE("Dropping a waiting client is not reported", "[player_server][shard_change]")
{
	Fixture f;
	const auto playing = f.Enter(7);
	const auto waiting = f.Reserve(100, 7);
	f.server.DropWaiting(100);
	REQUIRE(f.Pump([&waiting]() { return waiting->isLost; }));
	f.Wait(Milliseconds(30));
	CHECK(f.host.waitingLost.empty());
	CHECK_FALSE(playing->isLost);
	CHECK(f.server.IsConnected(7));
}

TEST_CASE("A waiting client that falls silent is given up", "[player_server][shard_change]")
{
	Fixture f(FastLimits());
	const auto waiting = f.Reserve(100, 7);
	REQUIRE(f.Pump([&f]() { return !f.host.waitingLost.empty(); }));
	CHECK(f.host.lost.empty());
}

TEST_CASE("A ping is answered at once and never reaches the world", "[player_server][latency]")
{
	PlayerServerLimits limits;
	limits.sendInterval = std::chrono::hours(1);
	Fixture f(limits);
	const auto client = f.Enter(7);
	client->Send(game::client_realm_packet::Ping, sizeof(uint32));
	REQUIRE(f.Pump([&client]() { return !client->received.empty(); }));
	CHECK(client->received == std::vector<uint16>{ game::realm_client_packet::Pong });
	CHECK(f.host.packets.empty());

	client->Send(game::client_realm_packet::Ping);
	CHECK(f.Pump([&client]() { return client->isLost; }));
}

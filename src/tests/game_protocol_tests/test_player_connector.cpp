// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The player's two connections, against a realm and a world node played by the test over real
// local sockets.

#include "catch.hpp"

#include "game_protocol/node_ticket.h"
#include "game_protocol/ping.h"
#include "game_protocol/player_connector.h"

#include "asio/ip/tcp.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace mmo;
using namespace mmo::game;

namespace
{
	using Milliseconds = std::chrono::milliseconds;

	const BigNumber sessionKey(String("112233445566778899AABBCCDDEEFF"));
	constexpr uint64 characterId = 77;

	/// The character appears with this packet of the node.
	constexpr uint16 SpawnOpCode = realm_client_packet::UpdateObject;

	class TestPlayer final : public PlayerConnector, public game::IConnectorListener
	{
	public:
		using PlayerConnector::PlayerConnector;

		std::vector<uint16> handled;
		bool hasCharacter { false };
		bool isLost { false };
		int switches { 0 };

		bool connectionEstablished(const bool success) override
		{
			return success;
		}

		void connectionLost() override
		{
			EndPlayerSession();
			isLost = true;
		}

		void connectionMalformedPacket() override
		{
			connectionLost();
		}

		PacketParseResult connectionPacketReceived(IncomingPacket& packet) override
		{
			return ReceiveFromRealm(packet);
		}

		void Begin() { StartPlayerSession(sessionKey); }

	protected:
		PacketParseResult HandlePlayerPacket(IncomingPacket& packet) override
		{
			handled.push_back(packet.GetId());
			if (packet.GetId() == SpawnOpCode)
			{
				hasCharacter = true;
			}
			else if (packet.GetId() == realm_client_packet::NewWorld)
			{
				hasCharacter = false;
			}
			return PacketParseResult::Pass;
		}

		bool HasOwnCharacter() const override { return hasCharacter; }

		void OnNodeSwitched() override
		{
			++switches;
			hasCharacter = false;
		}
	};

	/// One accepted connection on the side of the test.
	class Peer final : public game::IConnectionListener
	{
	public:
		std::shared_ptr<game::Connection> connection;
		std::vector<uint16> received;
		bool isLost { false };

		/// Set for the node: its half of the handshake.
		std::optional<NodeKey> ticketKey;
		NodeNonce nonce{};
		bool isProven { false };
		bool shouldLie { false };

		/// Whether pings are answered, as a server does.
		bool isAnswering { false };

		/// Whether the test calls Challenge itself.
		bool isHesitating { false };
		uint64 lostTicket { 0 };

		void Send(const uint16 opCode) const
		{
			connection->sendSinglePacket([opCode](OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet.Finish();
			});
		}

		void SendTicket(const uint16 opCode, const uint64 ticketId) const
		{
			connection->sendSinglePacket([opCode, ticketId](OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet << io::write<uint64>(ticketId);
				packet.Finish();
			});
		}

		void Challenge()
		{
			REQUIRE(GenerateNonce(nonce));
			connection->sendSinglePacket([this](OutgoingPacket& packet)
			{
				packet.Start(realm_client_packet::NodeChallenge);
				packet << io::write_range(nonce);
				packet.Finish();
			});
		}

		void connectionLost() override { isLost = true; }
		void connectionMalformedPacket() override { isLost = true; }

		PacketParseResult connectionPacketReceived(IncomingPacket& packet) override
		{
			if (packet.GetId() == client_realm_packet::NodeConnectionLost)
			{
				packet >> io::read<uint64>(lostTicket);
			}

			if (packet.GetId() != client_realm_packet::NodeProof)
			{
				received.push_back(packet.GetId());
				if (isAnswering && (packet.GetId() == client_realm_packet::Ping || packet.GetId() == client_realm_packet::PingNode))
				{
					return AnswerPing(*connection, packet);
				}
				return PacketParseResult::Pass;
			}

			uint64 ticketId = 0;
			NodeNonce clientNonce;
			NodeKey proof;
			REQUIRE((packet >> io::read<uint64>(ticketId) >> io::read_range(clientNonce) >> io::read_range(proof)));
			REQUIRE(proof == ComputeClientProof(*ticketKey, nonce, clientNonce));

			NodeKey answer = ComputeNodeProof(*ticketKey, nonce, clientNonce);
			if (shouldLie)
			{
				answer[5] ^= 1;
			}
			connection->sendSinglePacket([&answer](OutgoingPacket& outPacket)
			{
				outPacket.Start(realm_client_packet::NodeProof);
				outPacket << io::write_range(answer);
				outPacket.Finish();
			});

			NodeKey cipherKey = DeriveCipherKey(*ticketKey, nonce, clientNonce);
			connection->GetCrypt().SetKey(cipherKey.data(), cipherKey.size());
			connection->GetCrypt().Init();
			isProven = true;
			return PacketParseResult::Pass;
		}
	};

	struct Fixture
	{
		asio::io_service ioService;
		asio::ip::tcp::acceptor realmAcceptor { ioService, asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0) };
		asio::ip::tcp::acceptor nodeAcceptor { ioService, asio::ip::tcp::endpoint(asio::ip::address_v4::loopback(), 0) };
		Peer realm;
		std::shared_ptr<TestPlayer> player = std::make_shared<TestPlayer>(ioService);
		uint64 nextTicket { 1000 };

		Fixture()
		{
			Accept(realmAcceptor, realm);
			player->connect("127.0.0.1", realmAcceptor.local_endpoint().port(), *player, ioService);
			REQUIRE(Pump([this]() { return realm.connection->IsConnected() && player->IsConnected(); }));
			Wait(Milliseconds(30));
			player->Begin();
		}

		~Fixture()
		{
			player->resetListener();
			realm.connection->resetListener();
		}

		void Accept(asio::ip::tcp::acceptor& acceptor, Peer& peer)
		{
			peer.connection = game::Connection::Create(ioService, &peer);
			acceptor.async_accept(peer.connection->getSocket(), [&peer](const asio::error_code& error)
			{
				if (!error)
				{
					peer.connection->startReceiving();
					if (peer.ticketKey && !peer.isHesitating)
					{
						peer.Challenge();
					}
				}
			});
		}

		template<class Predicate>
		bool Pump(Predicate predicate, const Milliseconds timeout = Milliseconds(3000))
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

		void SendEnterNode(const EnterNodeData& data, const uint16 opCode = realm_client_packet::EnterNode) const
		{
			realm.connection->sendSinglePacket([&data, opCode](OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet << data;
				packet.Finish();
			});
		}

		/// Announces a direct route to the node played by the peer.
		uint64 Announce(Peer& node, const uint16 opCode = realm_client_packet::EnterNode)
		{
			EnterNodeData data;
			data.isDirect = true;
			data.address = "127.0.0.1";
			data.port = nodeAcceptor.local_endpoint().port();
			data.ticketId = ++nextTicket;
			data.characterId = characterId;
			node.ticketKey = DeriveTicketKey(sessionKey, data.ticketId, data.characterId);
			Accept(nodeAcceptor, node);
			SendEnterNode(data, opCode);
			return data.ticketId;
		}

		/// The player is in the world of one node and waits at another.
		uint64 PlayAndWait(Peer& node, Peer& waiting)
		{
			Enter(node);
			node.Send(SpawnOpCode);
			REQUIRE(Pump([this]() { return player->hasCharacter; }));
			player->handled.clear();

			const uint64 ticketId = Announce(waiting, realm_client_packet::PrepareNode);
			REQUIRE(Pump([this, &waiting]() { return waiting.isProven && player->IsWaitingNodeConnected(); }));
			return ticketId;
		}

		void Enter(Peer& node)
		{
			Announce(node);
			REQUIRE(Pump([this, &node]() { return node.isProven && player->IsNodeConnected(); }));
		}

		void SendFromPlayer(const uint16 opCode) const
		{
			player->sendSinglePacket([opCode](OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet.Finish();
			});
		}
	};

	using OpCodes = std::vector<uint16>;
}

TEST_CASE("EnterNode survives the trip over the wire", "[player_connector]")
{
	EnterNodeData data;
	data.isDirect = true;
	data.address = "node.example";
	data.port = 8140;
	data.ticketId = 5;
	data.characterId = 6;

	Buffer buffer;
	io::StringSink sink(buffer);
	io::Writer writer(sink);
	writer << data;

	io::MemorySource source(buffer.data(), buffer.data() + buffer.size());
	io::Reader reader(source);
	EnterNodeData read;
	REQUIRE((reader >> read));
	CHECK(read.isDirect);
	CHECK(read.address == "node.example");
	CHECK(read.port == 8140);
	CHECK(read.ticketId == 5);
	CHECK(read.characterId == 6);
	CHECK(source.end());
}

TEST_CASE("Without a direct route everything goes to the realm", "[player_connector]")
{
	Fixture f;
	f.SendEnterNode(EnterNodeData());
	f.realm.Send(realm_client_packet::GroupList);
	REQUIRE(f.Pump([&f]() { return !f.player->handled.empty(); }));
	CHECK_FALSE(f.player->IsDirect());

	f.SendFromPlayer(client_realm_packet::MoveHeartBeat);
	f.SendFromPlayer(client_realm_packet::ChatMessage);
	REQUIRE(f.Pump([&f]() { return f.realm.received.size() == 2; }));
	CHECK(f.realm.received == OpCodes{ client_realm_packet::MoveHeartBeat, client_realm_packet::ChatMessage });
}

TEST_CASE("On a direct route each packet goes to its own server", "[player_connector]")
{
	Fixture f;
	Peer node;
	node.isHesitating = true;
	f.Announce(node);

	// The node is not there yet: what is meant for it is dropped, as the realm would.
	REQUIRE(f.Pump([&]() { return f.player->IsDirect() && node.connection->IsConnected(); }));
	f.SendFromPlayer(client_realm_packet::MoveStop);
	node.Challenge();
	REQUIRE(f.Pump([&f]() { return f.player->IsNodeConnected(); }));

	f.SendFromPlayer(client_realm_packet::MoveHeartBeat);
	f.SendFromPlayer(client_realm_packet::ChatMessage);
	f.SendFromPlayer(client_realm_packet::CastSpell);
	REQUIRE(f.Pump([&]() { return node.received.size() == 2 && f.realm.received.size() == 1; }));
	CHECK(node.received == OpCodes{ client_realm_packet::MoveHeartBeat, client_realm_packet::CastSpell });
	CHECK(f.realm.received == OpCodes{ client_realm_packet::ChatMessage });

	node.Send(SpawnOpCode);
	node.Send(realm_client_packet::SpellGo);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 2; }));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::SpellGo });
}

TEST_CASE("Realm packets wait until the own character has appeared", "[player_connector]")
{
	Fixture f;
	Peer node;
	f.Enter(node);

	f.realm.Send(realm_client_packet::GroupList);
	f.realm.Send(realm_client_packet::ChatMessage);
	f.Wait(Milliseconds(50));
	CHECK(f.player->handled.empty());

	node.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 3; }));
	f.realm.Send(realm_client_packet::ActionButtons);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 4; }));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::GroupList, realm_client_packet::ChatMessage, realm_client_packet::ActionButtons });
}

TEST_CASE("Held packets survive a second EnterNode and are handled once", "[player_connector]")
{
	Fixture f;
	Peer first;
	f.Enter(first);
	f.realm.Send(realm_client_packet::GroupList);
	f.Wait(Milliseconds(30));

	SECTION("direct")
	{
		Peer second;
		f.Enter(second);
		CHECK(f.player->handled.empty());
		second.Send(SpawnOpCode);
		REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 2; }));
		f.Wait(Milliseconds(30));
		CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::GroupList });
		CHECK(first.isLost);
		second.connection->resetListener();
	}

	SECTION("through the realm")
	{
		f.SendEnterNode(EnterNodeData());
		REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 1; }));
		CHECK_FALSE(f.player->IsDirect());
		REQUIRE(f.Pump([&first]() { return first.isLost; }));
	}

	// Leaving the first node was the realm's wish.
	CHECK(f.realm.received.empty());
}

TEST_CASE("Failures and kicks are not held back", "[player_connector]")
{
	for (const uint16 opCode : { realm_client_packet::EnterWorldFailed, realm_client_packet::KickReason })
	{
		Fixture f;
		Peer node;
		f.Enter(node);
		f.realm.Send(opCode);
		REQUIRE(f.Pump([&f]() { return !f.player->handled.empty(); }));
		CHECK(f.player->handled == OpCodes{ opCode });
	}
}

TEST_CASE("The realm's word ends the node connection, whatever is still under way", "[player_connector]")
{
	for (const uint16 opCode : { realm_client_packet::NewWorld, realm_client_packet::LogoutResponse,
		realm_client_packet::EnterWorldFailed, realm_client_packet::KickReason })
	{
		Fixture f;
		Peer node;
		f.Enter(node);
		node.Send(SpawnOpCode);
		REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 1; }));

		// The node's packets are slow, the realm overtakes them.
		f.player->SetArtificialDelay(Milliseconds(0), Milliseconds(100));
		node.Send(realm_client_packet::TransferPending);
		f.Wait(Milliseconds(30));
		f.realm.Send(opCode);
		f.Wait(Milliseconds(200));

		CHECK(f.player->handled == OpCodes{ SpawnOpCode, opCode });
		CHECK_FALSE(f.player->IsNodeConnected());
		CHECK(node.isLost);
		CHECK(f.realm.received.empty());
	}
}

TEST_CASE("A node connection that breaks is reported to the realm", "[player_connector]")
{
	Fixture f;
	Peer node;
	uint64 ticket = 0;

	SECTION("cut")
	{
		ticket = f.Announce(node);
		REQUIRE(f.Pump([&f]() { return f.player->IsNodeConnected(); }));
		node.connection->Abort();
	}

	SECTION("the node cannot prove itself")
	{
		node.shouldLie = true;
		ticket = f.Announce(node);
	}

	SECTION("nobody listens")
	{
		EnterNodeData data;
		data.isDirect = true;
		data.address = "127.0.0.1";
		data.port = f.nodeAcceptor.local_endpoint().port();
		data.ticketId = ticket = 4711;
		data.characterId = characterId;
		f.nodeAcceptor.close();
		f.SendEnterNode(data);
	}

	REQUIRE(f.Pump([&f]() { return f.realm.lostTicket != 0; }, Milliseconds(6000)));
	CHECK(f.realm.lostTicket == ticket);
	CHECK_FALSE(f.player->IsNodeConnected());
	CHECK_FALSE(f.player->isLost);
}

TEST_CASE("After a farewell the player waits for the realm", "[player_connector]")
{
	for (const int nodeDelay : { 0, 50 })
	{
		Fixture f;
		f.player->SetArtificialDelay(Milliseconds(0), Milliseconds(nodeDelay));
		f.player->SetTickInterval(Milliseconds(20));
		f.player->Begin();
		Peer node;
		f.Enter(node);
		node.Send(SpawnOpCode);
		node.Send(realm_client_packet::NodeFarewell);
		node.connection->close();
		f.Wait(Milliseconds(100));
		CHECK(f.realm.lostTicket == 0);
		CHECK_FALSE(f.player->isLost);

		SECTION("and goes on with it " + std::to_string(nodeDelay))
		{
			f.realm.Send(realm_client_packet::NewWorld);
			f.Wait(Milliseconds(400));
			CHECK_FALSE(f.player->isLost);
		}

		SECTION("and gives up if nothing comes " + std::to_string(nodeDelay))
		{
			CHECK(f.Pump([&f]() { return f.player->isLost; }, Milliseconds(2000)));
		}
	}
}

TEST_CASE("Both connections are kept alive", "[player_connector]")
{
	Fixture f;
	Peer node;
	f.Enter(node);
	f.player->SetTickInterval(Milliseconds(2));
	f.player->Begin();

	CHECK(f.Pump([&]()
	{
		return node.received == OpCodes{ client_realm_packet::KeepAlive } && f.realm.received == OpCodes{ client_realm_packet::KeepAlive };
	}));
}

TEST_CASE("A delayed realm packet still arrives when the realm hangs up", "[player_connector]")
{
	Fixture f;
	f.player->SetArtificialDelay(Milliseconds(500), Milliseconds(0));
	f.realm.Send(realm_client_packet::KickReason);
	f.realm.connection->close();
	REQUIRE(f.Pump([&f]() { return f.player->isLost; }));
	CHECK(f.player->handled == OpCodes{ realm_client_packet::KickReason });
}

TEST_CASE("A client that waits at a second node plays on at the first", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	f.PlayAndWait(node, waiting);

	f.SendFromPlayer(client_realm_packet::MoveHeartBeat);
	f.realm.Send(realm_client_packet::ChatMessage);
	node.Send(realm_client_packet::SpellGo);
	REQUIRE(f.Pump([&]() { return node.received.size() == 1 && f.player->handled.size() == 2; }));
	CHECK(f.player->IsNodeConnected());
	CHECK_FALSE(f.player->IsSwitchingNode());
	CHECK(f.player->switches == 0);
	CHECK(waiting.received.empty());
	CHECK_FALSE(node.isLost);
}

TEST_CASE("SwitchNode makes the waiting node the one that counts", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	const uint64 ticketId = f.PlayAndWait(node, waiting);

	node.SendTicket(realm_client_packet::SwitchNode, ticketId);
	node.Send(realm_client_packet::SpellGo);
	REQUIRE(f.Pump([&f]() { return f.player->switches == 1; }));
	CHECK(f.player->IsSwitchingNode());
	CHECK_FALSE(f.player->IsWaitingNodeConnected());
	REQUIRE(f.Pump([&node]() { return node.isLost; }));

	// The new node does not have the character yet.
	f.SendFromPlayer(client_realm_packet::CastSpell);
	f.realm.Send(realm_client_packet::GroupList);
	f.Wait(Milliseconds(50));
	CHECK(waiting.received.empty());
	CHECK(f.player->handled.empty());

	waiting.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 2; }));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::GroupList });
	CHECK_FALSE(f.player->IsSwitchingNode());

	f.SendFromPlayer(client_realm_packet::MoveHeartBeat);
	REQUIRE(f.Pump([&waiting]() { return waiting.received.size() == 1; }));
	CHECK(waiting.received == OpCodes{ client_realm_packet::MoveHeartBeat });
	CHECK(f.player->switches == 1);
	CHECK(f.realm.received.empty());
}

TEST_CASE("The new node may be faster than the farewell of the old one", "[player_connector][shard_change]")
{
	for (const int nodeDelay : { 0, 50 })
	{
		Fixture f;
		f.player->SetArtificialDelay(Milliseconds(0), Milliseconds(nodeDelay));
		Peer node;
		Peer waiting;
		const uint64 ticketId = f.PlayAndWait(node, waiting);

		waiting.Send(SpawnOpCode);
		REQUIRE(f.Pump([&f]() { return f.player->hasCharacter && f.player->switches == 1; }));
		REQUIRE(f.Pump([&node]() { return node.isLost; }));
		CHECK(f.player->handled == OpCodes{ SpawnOpCode });

		// Too late, the client no longer listens.
		node.SendTicket(realm_client_packet::SwitchNode, ticketId);
		waiting.Send(realm_client_packet::SpellGo);
		REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 2; }));
		CHECK(f.player->switches == 1);
		CHECK(f.realm.lostTicket == 0);
	}
}

TEST_CASE("What the old node sent before the switch is still handled with a delay", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	const uint64 ticketId = f.PlayAndWait(node, waiting);
	f.player->SetArtificialDelay(Milliseconds(0), Milliseconds(60));

	node.Send(realm_client_packet::SpellGo);
	node.SendTicket(realm_client_packet::SwitchNode, ticketId);
	node.Send(realm_client_packet::SpellStart);
	node.connection->close();
	f.Wait(Milliseconds(20));
	waiting.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 2; }));
	f.Wait(Milliseconds(80));
	CHECK(f.player->handled == OpCodes{ realm_client_packet::SpellGo, SpawnOpCode });
	CHECK(f.player->switches == 1);
	CHECK(f.realm.lostTicket == 0);
}

TEST_CASE("The end of a connection is delayed like its packets", "[player_connector][shard_change]")
{
	// Otherwise the old node, which hangs up right after the switch, would undo the delay.
	Fixture f;
	Peer node, next;
	const uint64 ticketId = f.PlayAndWait(node, next);
	f.player->SetArtificialDelay(Milliseconds(0), Milliseconds(150));

	node.SendTicket(realm_client_packet::SwitchNode, ticketId);
	node.connection->close();
	f.Wait(Milliseconds(70));
	CHECK(f.player->switches == 0);
	CHECK(f.realm.received.empty());

	REQUIRE(f.Pump([&f]() { return f.player->switches == 1; }));
	next.Send(SpawnOpCode);
	f.Wait(Milliseconds(70));
	CHECK_FALSE(f.player->hasCharacter);
	REQUIRE(f.Pump([&f]() { return f.player->hasCharacter; }));
	CHECK(f.realm.received.empty());
}

TEST_CASE("The waiting connection stays if the old one breaks", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	f.PlayAndWait(node, waiting);
	node.connection->Abort();
	REQUIRE(f.Pump([&f]() { return f.realm.lostTicket != 0; }));
	CHECK(f.realm.lostTicket == f.nextTicket - 1);
	CHECK(f.player->IsWaitingNodeConnected());

	SECTION("and takes over if the handover had happened")
	{
		f.player->SetTickInterval(Milliseconds(10));
		f.player->Begin();
		waiting.Send(SpawnOpCode);
		REQUIRE(f.Pump([&f]() { return f.player->hasCharacter; }));
		f.Wait(Milliseconds(300));
		CHECK_FALSE(f.player->isLost);
		CHECK(f.player->IsNodeConnected());
	}

	SECTION("until the realm ends it")
	{
		f.realm.Send(realm_client_packet::EnterWorldFailed);
		REQUIRE(f.Pump([&waiting]() { return waiting.isLost; }));
		CHECK_FALSE(f.player->IsWaitingNodeConnected());
	}
}

TEST_CASE("The realm's word ends the waiting connection as well", "[player_connector][shard_change]")
{
	for (const uint16 opCode : { realm_client_packet::NewWorld, realm_client_packet::LogoutResponse,
		realm_client_packet::EnterWorldFailed, realm_client_packet::KickReason })
	{
		Fixture f;
		Peer node;
		Peer waiting;
		f.PlayAndWait(node, waiting);
		f.realm.Send(opCode);
		REQUIRE(f.Pump([&]() { return node.isLost && waiting.isLost; }));
		CHECK(f.player->switches == 0);
		CHECK(f.realm.received.empty());
	}
}

TEST_CASE("Losing the waiting connection disturbs nobody", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	const uint64 ticketId = f.PlayAndWait(node, waiting);

	SECTION("it breaks")
	{
		waiting.connection->Abort();
	}

	SECTION("the realm cancels it")
	{
		f.realm.SendTicket(realm_client_packet::CancelNode, ticketId + 1);
		f.Wait(Milliseconds(30));
		CHECK(f.player->IsWaitingNodeConnected());
		f.realm.SendTicket(realm_client_packet::CancelNode, ticketId);
	}

	SECTION("a second one replaces it")
	{
		Peer other;
		f.Announce(other, realm_client_packet::PrepareNode);
		REQUIRE(f.Pump([&other]() { return other.isProven; }));
		REQUIRE(f.Pump([&waiting]() { return waiting.isLost; }));
		CHECK(f.player->IsNodeConnected());
		other.connection->resetListener();
		return;
	}

	REQUIRE(f.Pump([&f]() { return !f.player->IsWaitingNodeConnected(); }));
	f.SendFromPlayer(client_realm_packet::MoveHeartBeat);
	REQUIRE(f.Pump([&node]() { return node.received.size() == 1; }));
	CHECK(f.player->IsNodeConnected());
	CHECK(f.player->switches == 0);
	CHECK(f.realm.received.empty());
}

TEST_CASE("After a switch to nowhere the client waits for the realm", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	const uint64 ticketId = f.PlayAndWait(node, waiting);
	waiting.connection->Abort();
	REQUIRE(f.Pump([&f]() { return !f.player->IsWaitingNodeConnected(); }));

	node.SendTicket(realm_client_packet::SwitchNode, ticketId);
	REQUIRE(f.Pump([&f]() { return f.player->switches == 1; }));
	f.SendFromPlayer(client_realm_packet::MoveHeartBeat);
	f.Wait(Milliseconds(30));
	CHECK_FALSE(f.player->isLost);

	f.realm.Send(realm_client_packet::NewWorld);
	REQUIRE(f.Pump([&f]() { return !f.player->handled.empty(); }));
	CHECK(f.player->handled == OpCodes{ realm_client_packet::NewWorld });
	CHECK_FALSE(f.player->IsSwitchingNode());
}

TEST_CASE("The waiting connection is kept alive, too", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	Peer waiting;
	f.PlayAndWait(node, waiting);
	f.player->SetTickInterval(Milliseconds(2));
	f.player->Begin();
	CHECK(f.Pump([&]() { return !waiting.received.empty() && !node.received.empty(); }));
	CHECK(waiting.received.front() == client_realm_packet::KeepAlive);
}

TEST_CASE("Paced packets are handled when asked for, in their order", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	f.Enter(node);
	f.player->SetPacing(true);

	node.Send(SpawnOpCode);
	node.Send(realm_client_packet::SpellGo);
	node.Send(realm_client_packet::SpellStart);
	f.Wait(Milliseconds(50));
	CHECK(f.player->handled.empty());

	// At least one packet, however small the budget.
	f.player->ProcessPacedPackets(std::chrono::microseconds(0));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode });

	// Those that already wait keep their place when the pacing ends.
	f.player->SetPacing(false);
	node.Send(realm_client_packet::SpellFailure);
	f.Wait(Milliseconds(50));
	CHECK(f.player->handled.size() == 1);
	f.player->ProcessPacedPackets(std::chrono::seconds(1));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::SpellGo, realm_client_packet::SpellStart, realm_client_packet::SpellFailure });

	node.Send(realm_client_packet::SpellGo);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 5; }));
}

TEST_CASE("The end of a connection waits behind its paced packets", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	f.Enter(node);
	node.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->hasCharacter; }));
	f.player->SetPacing(true);

	node.Send(realm_client_packet::NodeFarewell);
	node.connection->close();
	f.Wait(Milliseconds(50));
	f.player->ProcessPacedPackets(std::chrono::seconds(1));
	f.Wait(Milliseconds(50));
	CHECK(f.realm.lostTicket == 0);
	CHECK(f.realm.received.empty());
}

TEST_CASE("Pacing survives a second switch", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node, second, third;
	const uint64 secondTicket = f.PlayAndWait(node, second);
	node.SendTicket(realm_client_packet::SwitchNode, secondTicket);
	REQUIRE(f.Pump([&f]() { return f.player->switches == 1; }));
	f.player->SetPacing(true);
	second.Send(SpawnOpCode);
	second.Send(realm_client_packet::SpellGo);

	const uint64 thirdTicket = f.Announce(third, realm_client_packet::PrepareNode);
	REQUIRE(f.Pump([&]() { return third.isProven && f.player->IsWaitingNodeConnected(); }));
	second.SendTicket(realm_client_packet::SwitchNode, thirdTicket);
	second.connection->close();
	f.Wait(Milliseconds(30));
	third.Send(SpawnOpCode);
	f.Wait(Milliseconds(30));
	CHECK(f.player->switches == 1);
	CHECK(f.player->handled.empty());

	f.player->ProcessPacedPackets(std::chrono::seconds(1));
	CHECK(f.player->switches == 2);
	CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::SpellGo, SpawnOpCode });
	CHECK(f.realm.lostTicket == 0);
}

TEST_CASE("A change of the map drops the paced packets", "[player_connector][shard_change]")
{
	Fixture f;
	Peer node;
	f.Enter(node);
	node.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->hasCharacter; }));
	f.player->SetPacing(true);
	node.Send(realm_client_packet::SpellGo);
	f.Wait(Milliseconds(30));
	f.realm.Send(realm_client_packet::NewWorld);
	REQUIRE(f.Pump([&f]() { return f.player->handled.size() == 2; }));
	f.player->ProcessPacedPackets(std::chrono::seconds(1));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode, realm_client_packet::NewWorld });
}

TEST_CASE("Pings measure both servers of a direct route", "[player_connector][latency]")
{
	Fixture f;
	Peer node;
	f.realm.isAnswering = true;
	node.isAnswering = true;
	f.player->SetPingInterval(Milliseconds(100));
	f.player->SetMeasuring(true);
	f.Enter(node);

	// Nobody is asked before the character is in the world.
	f.Wait(Milliseconds(250));
	CHECK(f.realm.received.empty());
	CHECK_FALSE(f.player->GetRealmLatency());

	node.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->GetRealmLatency() && f.player->GetNodeLatency(); }));
	CHECK(f.realm.received.front() == client_realm_packet::Ping);
	CHECK(node.received.front() == client_realm_packet::Ping);

	// The answers are not for the game.
	CHECK(f.player->handled == OpCodes{ SpawnOpCode });
	REQUIRE(f.Pump([&f]() { return f.player->GetTraffic().GetSentPerSecond() > 0.0f; }));
	CHECK(f.player->GetTraffic().GetReceivedPerSecond() > 0.0f);

	f.player->SetMeasuring(false);
	f.Wait(Milliseconds(50));
	const size_t count = f.realm.received.size();
	f.Wait(Milliseconds(300));
	CHECK(f.realm.received.size() == count);
	CHECK_FALSE(f.player->GetRealmLatency());
	CHECK_FALSE(f.player->GetNodeLatency());
}

TEST_CASE("Without a direct route the node is asked through the realm", "[player_connector][latency]")
{
	Fixture f;
	f.realm.isAnswering = true;
	f.player->SetMeasuring(true);
	f.player->hasCharacter = true;
	REQUIRE(f.Pump([&f]() { return f.player->GetRealmLatency() && f.player->GetNodeLatency(); }));
	CHECK(f.realm.received == OpCodes{ client_realm_packet::Ping, client_realm_packet::PingNode });
}

TEST_CASE("Answers to pings are neither held back nor paced", "[player_connector][latency]")
{
	Fixture f;
	Peer node;
	node.isAnswering = true;
	f.player->SetPingInterval(Milliseconds(100));
	f.Enter(node);
	node.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->hasCharacter; }));

	f.player->SetPacing(true);
	node.Send(realm_client_packet::SpellGo);
	f.player->SetMeasuring(true);
	REQUIRE(f.Pump([&f]() { return f.player->GetNodeLatency().has_value(); }));
	CHECK(f.player->handled == OpCodes{ SpawnOpCode });
}

TEST_CASE("The latency of a node is forgotten with its connection", "[player_connector][latency]")
{
	Fixture f;
	Peer node;
	node.isAnswering = true;
	f.player->SetMeasuring(true);
	f.Enter(node);
	node.Send(SpawnOpCode);
	REQUIRE(f.Pump([&f]() { return f.player->GetNodeLatency().has_value(); }));

	f.player->CutNodeConnection();
	REQUIRE(f.Pump([&f]() { return !f.player->IsNodeConnected(); }));
	CHECK_FALSE(f.player->GetNodeLatency());
}

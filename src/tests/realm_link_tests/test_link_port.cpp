// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "link_test_net.h"

#include "realm_link/link_port.h"
#include "realm_link/link_proof.h"

using namespace mmo;

namespace
{
	struct Listener final : auth::IConnectionListener
	{
		int32 lost = 0;
		std::vector<uint8> packets;
		void connectionLost() override { ++lost; }
		void connectionMalformedPacket() override { ++lost; }
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			packets.push_back(packet.GetId());
			return PacketParseResult::Pass;
		}
	};

	struct PortFixture : LinkTestLoop
	{
		LinkPort port{ io, [this]() { return now; }, 0, Loopback };
		Listener client;
		Listener taken;
		std::shared_ptr<auth::Connection> clientConnection = auth::Connection::create(io, &client);
		std::shared_ptr<auth::Connection> takenConnection;
		std::vector<String> takers;
		uint8 kind = 0;

		PortFixture()
		{
			port.OnLogin(LinkKind::Worker, Take("worker login"));
			port.OnLogin(LinkKind::Node, Take("node login"));
			port.OnPeer(LinkKind::Node, Take("node"));
			clientConnection->getSocket().connect({ Loopback, port.GetPort() });
			clientConnection->startReceiving();
		}

		~PortFixture() override
		{
			clientConnection->resetListener();
			if (takenConnection)
			{
				takenConnection->resetListener();
			}
		}

		LinkPort::Taker Take(const String& name)
		{
			return [this, name](const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)
			{
				takers.push_back(name);
				first >> io::read<uint8>(kind);
				takenConnection = connection;
				connection->setListener(taken);
				return PacketParseResult::Pass;
			};
		}

		void Send(const uint8 id, const LinkKind sentKind, const bool flush = true)
		{
			clientConnection->sendSinglePacket([id, sentKind](auth::OutgoingPacket& packet)
			{
				packet.Start(id);
				packet << io::write<uint8>(sentKind);
				packet.Finish();
			}, flush);
		}

		void Update() override { port.Update(); }
	};
}

TEST_CASE_METHOD(PortFixture, "The first packet decides who takes a connection", "[link_port]")
{
	const auto [id, sentKind, taker] = GENERATE(table<uint8, LinkKind, String>({
		{ auth::realm_link_packet::LogonChallenge, LinkKind::Worker, "worker login" },
		{ auth::realm_link_packet::LogonChallenge, LinkKind::Node, "node login" },
		{ auth::realm_link_packet::PeerHello, LinkKind::Node, "node" } }));
	Send(id, sentKind);
	REQUIRE(RunUntil([&]() { return !takers.empty(); }));
	CHECK(takers == std::vector<String>{ taker });
	CHECK(kind == static_cast<uint8>(sentKind));
}

TEST_CASE_METHOD(PortFixture, "What nobody expects closes the connection", "[link_port]")
{
	SECTION("A message")
	{
		Send(auth::realm_link_packet::Message, LinkKind::Worker);
	}
	SECTION("Somebody nobody takes")
	{
		Send(auth::realm_link_packet::PeerHello, LinkKind::Worker);
	}
	SECTION("A kind that does not exist")
	{
		Send(auth::realm_link_packet::LogonChallenge, static_cast<LinkKind>(0));
	}
	SECTION("Nobody takes it any more")
	{
		port.OnLogin(LinkKind::Node, nullptr);
		Send(auth::realm_link_packet::LogonChallenge, LinkKind::Node);
	}
	REQUIRE(RunUntil([&]() { return client.lost == 1; }));
	CHECK(takers.empty());
}

TEST_CASE_METHOD(PortFixture, "Whoever says nothing for fifteen seconds is closed", "[link_port]")
{
	Pass(constants::OneSecond * 14);
	CHECK(client.lost == 0);
	Pass(constants::OneSecond * 2);
	CHECK(RunUntil([&]() { return client.lost == 1; }));
}

TEST_CASE_METHOD(PortFixture, "What arrives together with the first packet is not lost", "[link_port]")
{
	Send(auth::realm_link_packet::PeerHello, LinkKind::Node, false);
	Send(auth::realm_link_packet::PeerProof, LinkKind::Node, false);
	Send(auth::realm_link_packet::Message, LinkKind::Node);
	REQUIRE(RunUntil([&]() { return taken.packets.size() == 2; }));
	CHECK(taken.packets == std::vector<uint8>{ auth::realm_link_packet::PeerProof, auth::realm_link_packet::Message });

	// It belongs to somebody now.
	Pass(constants::OneSecond * 20);
	CHECK(client.lost == 0);
}

TEST_CASE("Both sides prove the same secret", "[link_proof]")
{
	const game::NodeKey secret{ 1, 2, 3 };
	const game::NodeKey other{ 1, 2, 4 };
	LinkProof caller{ true };
	LinkProof called{ false };
	REQUIRE(caller.IsUsable());
	CHECK(caller.GetNonce() != called.GetNonce());

	caller.SetOther(called.GetNonce(), secret);
	called.SetOther(caller.GetNonce(), secret);
	CHECK(called.Check(caller.GetOwnProof()));
	CHECK(caller.Check(called.GetOwnProof()));

	// Sending back what was received proves nothing.
	CHECK_FALSE(caller.Check(caller.GetOwnProof()));
	CHECK_FALSE(called.Check(called.GetOwnProof()));

	called.SetOther(caller.GetNonce(), other);
	CHECK_FALSE(called.Check(caller.GetOwnProof()));
	CHECK_FALSE(caller.Check(called.GetOwnProof()));

	CHECK_FALSE(LinkProof(true, [](game::NodeNonce&) { return false; }).IsUsable());
}

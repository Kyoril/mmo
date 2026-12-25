// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "link_test_net.h"

#include "realm_link/link_pair.h"
#include "realm_link/link_port.h"

using namespace mmo;

namespace
{
	LinkPair::Settings MakeSettings(const LinkKind own)
	{
		LinkPair::Settings settings;
		settings.ownKind = own;
		settings.ownNumber = own == LinkKind::Node ? 100 : 1;
		settings.otherNumber = own == LinkKind::Node ? 1 : 100;
		settings.link = 7;
		settings.secret = { 1, 2, 3 };
		return settings;
	}

	struct End
	{
		explicit End(const GameTime& clock, const LinkPair::Settings& settings)
			: pair([&clock]() { return clock; }, settings, [this](auth::IncomingPacket& packet)
			{
				uint32 value = 0;
				packet >> io::read<uint32>(value);
				received.push_back(value);
				return PacketParseResult::Pass;
			})
		{
		}

		void Send(const uint32 value) const
		{
			pair.GetSession().SendPacket([value](auth::OutgoingPacket& packet)
			{
				packet.Start(1);
				packet << io::write<uint32>(value);
				packet.Finish();
			});
		}

		std::vector<uint32> received;
		LinkPair pair;
		bool isGivenUp = false;
	};

	/// A worker with a port, and a node that connects through a wire.
	struct PairFixture : LinkTestLoop
	{
		LinkPort port{ io, [this]() { return now; }, 0, Loopback };
		Wire wire{ io, port.GetPort() };
		std::unique_ptr<End> worker = std::make_unique<End>(now, MakeSettings(LinkKind::Worker));
		std::unique_ptr<End> node;

		PairFixture()
		{
			port.OnPeer(LinkKind::Node, [this](const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)
			{
				LinkHello hello;
				REQUIRE(hello.Read(first));
				return worker ? worker->pair.Accept(connection, hello) : PacketParseResult::Disconnect;
			});
		}

		void ConnectNode(const LinkPair::Settings& settings = MakeSettings(LinkKind::Node))
		{
			node = std::make_unique<End>(now, settings);
			node->pair.Connect(io, "127.0.0.1", wire.GetPort());
		}

		void Update() override
		{
			port.Update();
			for (const auto& end : { worker.get(), node.get() })
			{
				if (end && !end->isGivenUp)
				{
					end->isGivenUp = !end->pair.Update();
				}
			}
		}

		[[nodiscard]] bool IsLinked() const { return worker->pair.IsConnected() && node->pair.IsConnected(); }
	};
}

TEST_CASE_METHOD(PairFixture, "What is sent before the node has connected arrives afterwards", "[link_pair]")
{
	worker->Send(1);
	worker->Send(2);
	Pass(constants::OneSecond * 20);
	CHECK_FALSE(worker->isGivenUp);
	ConnectNode();
	node->Send(3);
	REQUIRE(RunUntil([&]() { return node->received.size() == 2 && worker->received.size() == 1; }));
	CHECK(node->received == std::vector<uint32>{ 1, 2 });
	CHECK(worker->received == std::vector<uint32>{ 3 });
	Pass(constants::OneSecond * 60);
	CHECK(wire.connections == 1);
	CHECK(IsLinked());
}

TEST_CASE_METHOD(PairFixture, "Only the right node with the right secret and link gets in", "[link_pair]")
{
	LinkPair::Settings settings = MakeSettings(LinkKind::Node);
	SECTION("Another secret")
	{
		settings.secret[31] = 1;
	}
	SECTION("An old link")
	{
		settings.link = 6;
	}
	SECTION("Another node")
	{
		settings.ownNumber = 101;
	}
	worker->Send(1);
	ConnectNode(settings);
	REQUIRE(PassUntil([&]() { return wire.connections >= 3; }));
	CHECK(node->received.empty());
	CHECK_FALSE(worker->pair.IsConnected());
	CHECK_FALSE(node->pair.IsConnected());
}

TEST_CASE_METHOD(PairFixture, "An interruption loses nothing between node and worker", "[link_pair]")
{
	const bool isHalfOpen = GENERATE(false, true);
	ConnectNode();
	REQUIRE(RunUntil([&]() { return IsLinked(); }));
	std::vector<uint32> all;
	for (uint32 i = 1; i <= 100; ++i)
	{
		node->Send(i);
		worker->Send(i);
		all.push_back(i);
		if (i == 50)
		{
			io.poll();
			io.restart();
			isHalfOpen ? wire.CutForWorker() : wire.Cut();
			RunIdle();
		}
	}
	REQUIRE(PassUntil([&]() { return worker->received.size() >= 100 && node->received.size() >= 100; }));
	Pass(constants::OneSecond * 3);
	CHECK(worker->received == all);
	CHECK(node->received == all);
	CHECK(wire.connections == 2);
	CHECK(worker->pair.GetSession().IsConfirmed());
}

TEST_CASE_METHOD(PairFixture, "A link that stays broken is given up by both sides", "[link_pair]")
{
	ConnectNode();
	REQUIRE(RunUntil([&]() { return IsLinked(); }));
	SECTION("Five seconds after it was closed")
	{
		wire.SetBroken(true);
		RunIdle();
		Pass(constants::OneSecond * 4);
		CHECK_FALSE(worker->isGivenUp);
		CHECK_FALSE(node->isGivenUp);
		Pass(constants::OneSecond * 2);
	}
	SECTION("Thirty seconds after it fell silent")
	{
		wire.Freeze();
		wire.RefuseNew();
		// Fifteen seconds until the silence is noticed. Whoever closes first tells the other one, if the network lets it.
		Pass(constants::OneSecond * 14);
		CHECK(IsLinked());
		CHECK_FALSE(worker->isGivenUp);
		CHECK_FALSE(node->isGivenUp);
		Pass(constants::OneSecond * 33);
	}
	CHECK(worker->isGivenUp);
	CHECK(node->isGivenUp);
}

TEST_CASE_METHOD(PairFixture, "Whoever leaves on purpose is not waited for", "[link_pair]")
{
	ConnectNode();
	REQUIRE(RunUntil([&]() { return IsLinked(); }));
	End& leaving = GENERATE(true, false) ? *worker : *node;
	End& staying = &leaving == worker.get() ? *node : *worker;
	leaving.Send(5);
	leaving.pair.Leave();
	RunIdle();
	CHECK(staying.received == std::vector<uint32>{ 5 });
	Pass(250);
	CHECK(staying.isGivenUp);
}

TEST_CASE_METHOD(PairFixture, "A node that never comes is given up after thirty seconds", "[link_pair]")
{
	Pass(constants::OneSecond * 29);
	CHECK_FALSE(worker->isGivenUp);
	Pass(constants::OneSecond * 2);
	CHECK(worker->isGivenUp);
}

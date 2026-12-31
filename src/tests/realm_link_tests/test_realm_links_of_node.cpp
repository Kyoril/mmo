// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The links of a world node to workers. How it gets along with the hub is tested together with NodeServer.

#include "catch.hpp"
#include "link_test_net.h"

#include "realm_link/link_port.h"
#include "realm_link/link_server.h"
#include "realm_link/realm_links.h"

#include <memory>
#include <optional>
#include <utility>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint8 Number = 0x70;

	template<class Session>
	void SendNumber(Session& session, const uint32 value)
	{
		session.SendPacket([value](auth::OutgoingPacket& packet)
		{
			packet.Start(Number);
			packet << io::write<uint32>(value);
			packet.Finish();
		});
	}

	uint32 ReadNumber(auth::IncomingPacket& packet)
	{
		uint32 value = 0;
		packet >> io::read<uint32>(value);
		return value;
	}

	/// A worker with a port of its own.
	struct TestWorker
	{
		TestWorker(asio::io_service& io, const GameTime& now)
			: m_now(now)
			, port(io, [&now]() { return now; }, 0, Loopback)
			, wire(io, port.GetPort())
		{
			port.OnPeer(LinkKind::Node, [this](const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)
			{
				LinkHello hello;
				REQUIRE(hello.Read(first));
				return pair ? pair->Accept(connection, hello) : PacketParseResult::Disconnect;
			});
		}

		void Expect(const uint64 node, const WorkerId number, const uint64 link)
		{
			LinkPair::Settings settings;
			settings.ownKind = LinkKind::Worker;
			settings.ownNumber = number;
			settings.otherNumber = node;
			settings.link = link;
			settings.secret[0] = static_cast<uint8>(link);
			isGone = false;
			pair = std::make_unique<LinkPair>([this]() { return m_now; }, settings, [this](auth::IncomingPacket& packet)
			{
				received.push_back(ReadNumber(packet));
				return PacketParseResult::Pass;
			});
		}

		void Update()
		{
			port.Update();
			isGone = isGone || (pair && !pair->Update());
		}

	private:
		const GameTime& m_now;

	public:
		LinkPort port;
		Wire wire;
		std::unique_ptr<LinkPair> pair;
		std::vector<uint32> received;
		bool isGone = false;
	};

	/// A hub that tells the node what the test wants, and two workers.
	struct NodeLinksFixture : LinkTestLoop
	{
		std::function<GameTime()> clock = [this]() { return now; };
		LinkPort hubPort{ io, clock, 0, Loopback };
		Wire hubWire{ io, hubPort.GetPort() };
		std::vector<uint32> hubReceived;
		std::vector<std::pair<WorkerId, uint64>> reportedLost;
		bool takesOver = false;
		std::unique_ptr<LinkServer> hub = MakeHub();
		TestWorker first{ io, now };
		TestWorker second{ io, now };
		RealmLinks node{ io, clock };
		std::vector<std::pair<WorkerId, uint32>> received;
		std::vector<int32> events;
		int32 realmReplaced = 0;
		int32 nodesLost = 0;
		int32 hubsLost = 0;

		/// How often the hub was replaced when the node logged in.
		std::vector<int32> logins;

		int32 adoptions = 0;

		std::unique_ptr<LinkServer> MakeHub()
		{
			return std::make_unique<LinkServer>(hubPort, [](LinkKind, const String&, const std::function<void(std::optional<LinkCredentials>)>& found) { found(MakeCredentials(1, "NODE", "PASSWORD")); },
				clock, LinkServer::Settings{ LinkKind::Node, {}, { 1, [this](const String&, uint64) { return takesOver; } } }, [this](uint64, auth::IncomingPacket& packet)
				{
					hubReceived.push_back(ReadNumber(packet));
					return PacketParseResult::Pass;
				});
		}

		NodeLinksFixture()
		{
			node.adopted.connect([this]() { ++adoptions; });
			hub->lost.connect([this](uint64) { ++nodesLost; });
			node.SetHandlers([](auth::IncomingPacket&) { return PacketParseResult::Pass; }, [this](const WorkerId worker, auth::IncomingPacket& packet)
			{
				received.emplace_back(worker, ReadNumber(packet));
				return PacketParseResult::Pass;
			});
			node.workerLinked.connect([this](const WorkerId worker) { events.push_back(worker); });
			node.workerLost.connect([this](const WorkerId worker, const uint64 link)
			{
				reportedLost.emplace_back(worker, link);
				CHECK_FALSE(node.IsLinked(worker));
				events.push_back(-static_cast<int32>(worker));
			});
			node.realmReplaced.connect([this]() { ++realmReplaced; });
			node.hubLost.connect([this]() { ++hubsLost; });
			node.loggedIn.connect([this]() { logins.push_back(realmReplaced); });
			node.Login("127.0.0.1", hubWire.GetPort(), "NODE", HashOf("NODE", "PASSWORD"));
			REQUIRE(PassUntil([this]() { return node.IsLoggedIn(); }));
			first.Expect(1, 1, 11);
			second.Expect(1, 2, 12);
		}

		void Update() override
		{
			hubPort.Update();
			if (hub)
			{
				hub->Update();
			}
			first.Update();
			second.Update();
			node.Update();
		}

		/// Tells the node the workers: number and link.
		void Announce(const std::vector<std::pair<WorkerId, uint64>>& workers)
		{
			hub->Find(1)->SendPacket([&](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_world_packet::Workers);
				packet << io::write<uint16>(workers.size());
				for (const auto& [worker, link] : workers)
				{
					game::NodeKey secret{};
					secret[0] = static_cast<uint8>(link);
					packet << io::write<uint16>(worker) << io::write<uint64>(link) << io::write_dynamic_range<uint8>(String("127.0.0.1"))
						<< io::write<uint16>((worker == 1 ? first : second).wire.GetPort()) << io::write_range(secret);
				}
				packet.Finish();
			});
		}

		void SendTo(const WorkerId worker, const uint32 value)
		{
			node.SendTo(worker, [value](auth::OutgoingPacket& packet)
			{
				packet.Start(Number);
				packet << io::write<uint32>(value);
				packet.Finish();
			});
		}

		void LinkBoth()
		{
			Announce({ { 1, 11 }, { 2, 12 } });
			// The node is the last to know: it waits for the proof that a worker sends when it is connected itself.
			REQUIRE(PassUntil([this]() { return node.IsConnected(1) && node.IsConnected(2); }));
		}
	};
}

TEST_CASE_METHOD(NodeLinksFixture, "A node tells its workers apart", "[realm_links_of_node]")
{
	// Also what is sent from the signal on arrives.
	node.workerLinked.connect([this](const WorkerId worker) { SendTo(worker, 100u + worker); });
	LinkBoth();
	SendTo(1, 1);
	SendTo(2, 2);
	SendTo(3, 3);
	node.SendToWorkers([](auth::OutgoingPacket& packet)
	{
		packet.Start(Number);
		packet << io::write<uint32>(9);
		packet.Finish();
	});
	SendNumber(first.pair->GetSession(), 21);
	REQUIRE(PassUntil([&]() { return first.received.size() == 3 && second.received.size() == 3 && received.size() == 1; }));
	CHECK(first.received == std::vector<uint32>{ 101, 1, 9 });
	CHECK(second.received == std::vector<uint32>{ 102, 2, 9 });
	CHECK(received == std::vector<std::pair<WorkerId, uint32>>{ { 1, 21 } });

	// The same list again changes nothing.
	Announce({ { 1, 11 }, { 2, 12 } });
	Pass(constants::OneSecond);
	CHECK(events == std::vector<int32>{ 1, 2 });
}

TEST_CASE_METHOD(NodeLinksFixture, "A worker that is lost takes the others not with it", "[realm_links_of_node]")
{
	LinkBoth();
	events.clear();
	SECTION("Its connection stays away")
	{
		CHECK(node.IsConnected(1));
		first.wire.SetBroken(true);
		RunIdle();
		Pass(4750);
		CHECK(events.empty());
		CHECK_FALSE(node.IsConnected(1));
		CHECK(node.IsConnected(2));
		CHECK_FALSE(node.IsConnected(3));
		Pass(500);
		CHECK(events == std::vector<int32>{ -1 });
		CHECK(reportedLost == std::vector<std::pair<WorkerId, uint64>>{ { 1, 11 } });
	}
	SECTION("The hub has given the link a new number")
	{
		first.Expect(1, 1, 13);
		Announce({ { 1, 13 }, { 2, 12 } });
		REQUIRE(PassUntil([&]() { return events.size() == 2 && first.pair->IsConnected(); }));
		CHECK(events == std::vector<int32>{ -1, 1 });
		CHECK(reportedLost == std::vector<std::pair<WorkerId, uint64>>{ { 1, 11 } });
	}
	SECTION("The hub does not name it any more")
	{
		Announce({ { 2, 12 } });
		REQUIRE(PassUntil([&]() { return !events.empty(); }));
		CHECK(events == std::vector<int32>{ -1 });
		CHECK(reportedLost == std::vector<std::pair<WorkerId, uint64>>{ { 1, 11 } });
	}
	SendTo(2, 5);
	REQUIRE(PassUntil([&]() { return second.received.size() == 1; }));
	CHECK(realmReplaced == 0);
}

TEST_CASE_METHOD(NodeLinksFixture, "The links to the workers stay while the hub is lost", "[realm_links_of_node]")
{
	LinkBoth();
	events.clear();
	hubWire.SetBroken(true);
	RunIdle();
	Pass(constants::OneMinute);
	CHECK(hubsLost == 1);
	CHECK(nodesLost == 1);
	CHECK(realmReplaced == 0);
	CHECK_FALSE(node.IsLoggedIn());
	CHECK(node.IsConnected(1));
	SendTo(1, 5);
	SendNumber(second.pair->GetSession(), 6);
	REQUIRE(PassUntil([&]() { return !first.received.empty() && !received.empty(); }));
	CHECK(first.received == std::vector<uint32>{ 5 });
	CHECK(received == std::vector<std::pair<WorkerId, uint32>>{ { 2, 6 } });
	CHECK(events.empty());

	SECTION("A worker that is lost as well is noticed")
	{
		first.wire.SetBroken(true);
		RunIdle();
		Pass(5250);
		CHECK(events == std::vector<int32>{ -1 });
		CHECK(node.IsConnected(2));
	}
	SECTION("The node leaves without waiting for the hub")
	{
		int32 left = 0;
		SendTo(1, 7);
		node.Leave(constants::OneSecond * 5, [&]() { ++left; });
		const GameTime before = now;
		REQUIRE(PassUntil([&]() { return left == 1; }));
		CHECK(now - before < constants::OneSecond * 3);
		CHECK(first.received.size() == 2);
	}
	SECTION("Stopping ends everything at once")
	{
		node.Stop();
		first.port.Stop();
		first.wire.Stop();
		second.port.Stop();
		second.wire.Stop();
		hub->Stop();
		hubPort.Stop();
		hubWire.Stop();
		io.run_for(std::chrono::seconds(10));
		CHECK(io.stopped());
	}
}

TEST_CASE_METHOD(NodeLinksFixture, "The links to the workers survive another hub", "[realm_links_of_node]")
{
	LinkBoth();
	events.clear();
	const uint32 connections = first.wire.connections + second.wire.connections;
	hub->Stop(false);
	hub.reset();
	RunIdle();
	SendTo(1, 5);
	const bool isGivenUp = GENERATE(false, true);
	if (isGivenUp)
	{
		Pass(constants::OneSecond * 40);
		REQUIRE(hubsLost == 1);
	}
	takesOver = true;
	hub = MakeHub();
	REQUIRE(PassUntil([&]() { return adoptions == 1; }));
	CHECK(hubsLost == 1);
	CHECK(realmReplaced == 0);
	CHECK(logins == std::vector<int32>{ 0 });
	CHECK(node.IsLoggedIn());
	CHECK(node.IsConnected(1));
	CHECK(node.IsConnected(2));
	SendTo(1, 6);

	const std::vector<NodeReport::Link> links = node.GetWorkerLinks();
	REQUIRE(links.size() == 2);
	CHECK(links[0].worker == 1);
	CHECK(links[0].link == 11);
	CHECK(links[0].secret[0] == 11);
	CHECK(links[1].worker == 2);
	CHECK(links[1].link == 12);

	// The new one names the same links, and nothing changes.
	Announce({ { 1, 11 }, { 2, 12 } });
	SendNumber(second.pair->GetSession(), 7);
	REQUIRE(PassUntil([&]() { return first.received.size() == 2 && received.size() == 1; }));
	CHECK(first.received == std::vector<uint32>{ 5, 6 });
	CHECK(events.empty());
	CHECK(first.wire.connections + second.wire.connections == connections);
}

TEST_CASE_METHOD(NodeLinksFixture, "What a node saves when there is another hub still arrives at the workers", "[realm_links_of_node]")
{
	LinkBoth();
	events.clear();
	node.realmReplaced.connect([this]()
	{
		CHECK(node.IsLinked(1));
		for (uint32 i = 0; i < 50; ++i)
		{
			SendTo(1, i);
		}
	});
	SECTION("The hub was lost and comes back")
	{
		hubWire.SetBroken(true);
		RunIdle();
		Pass(constants::OneSecond * 10);
		CHECK(first.received.empty());
		first.wire.Cut();
		hubWire.SetBroken(false);
		REQUIRE(PassUntil([&]() { return first.received.size() == 50; }));
		REQUIRE(PassUntil([&]() { return logins.size() == 2; }));
		CHECK(logins == std::vector<int32>{ 0, 1 });
		CHECK(node.IsLoggedIn());
	}
	SECTION("The hub says goodbye, which is no crash")
	{
		first.wire.Cut();
		hub->Stop();
		hubPort.Stop();
		REQUIRE(PassUntil([&]() { return first.received.size() == 50; }));
		CHECK_FALSE(node.IsLoggedIn());
	}
	REQUIRE(PassUntil([&]() { return first.isGone && second.isGone; }));
	CHECK(first.pair->GetSession().HasLeft());
	CHECK(second.pair->GetSession().HasLeft());
	CHECK(hubsLost == 1);
	CHECK(realmReplaced == 1);
	CHECK(events.empty());
}

TEST_CASE_METHOD(NodeLinksFixture, "A node leaves after everything is confirmed", "[realm_links_of_node]")
{
	LinkBoth();
	first.wire.SetBroken(true);
	RunIdle();
	for (uint32 i = 0; i < 50; ++i)
	{
		SendTo(1, i);
	}
	int32 left = 0;
	node.Leave(constants::OneSecond * 5, [&]()
	{
		++left;
		CHECK(first.received.size() == 50);
	});

	// It takes no orders any more. This one arrives with the connection that the last confirmations need.
	SendNumber(first.pair->GetSession(), 1);
	Pass(constants::OneSecond * 2);
	CHECK(left == 0);
	first.wire.SetBroken(false);
	const GameTime before = now;
	REQUIRE(PassUntil([&]() { return left == 1; }));
	REQUIRE(PassUntil([&]() { return first.isGone && second.isGone && nodesLost == 1; }));
	// Well before the limit of five seconds; a busy computer needs some more steps of the clock.
	CHECK(now - before < 4000);
	CHECK(received.empty());
	Pass(constants::OneSecond * 10);
	CHECK(left == 1);
	CHECK(realmReplaced == 0);
	CHECK_FALSE(node.IsLoggedIn());
}

TEST_CASE_METHOD(NodeLinksFixture, "A node that gets no confirmation leaves after the limit", "[realm_links_of_node]")
{
	LinkBoth();
	first.wire.Freeze();
	first.wire.RefuseNew();
	SendTo(1, 1);
	int32 left = 0;
	node.Leave(constants::OneSecond * 5, [&]() { ++left; });
	Pass(4750);
	CHECK(left == 0);
	Pass(500);
	CHECK(left == 1);
	CHECK(first.received.empty());
}

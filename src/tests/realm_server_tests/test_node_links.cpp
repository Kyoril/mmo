// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The links of a worker to the world nodes, together with the hub and real connections on the loopback address.

#include "catch.hpp"

#include "realm_link/realm_links.h"
#include "realm_server/nodes/node_server.h"
#include "realm_server/sessions/node_links.h"
#include "tests/realm_link_tests/link_test_net.h"

#include "asio/post.hpp"

#include <map>
#include <memory>
#include <numeric>
#include <vector>

using namespace mmo;

namespace
{
	constexpr uint8 Number = 0x70;

	void WriteNumber(auth::OutgoingPacket& packet, const uint32 value)
	{
		packet.Start(Number);
		packet << io::write<uint32>(value);
		packet.Finish();
	}

	uint32 ReadNumber(auth::IncomingPacket& packet)
	{
		uint32 value = 0;
		packet >> io::read<uint32>(value);
		return value;
	}

	/// Stands for the World of a node.
	struct TestSession final : INodeSession
	{
		TestSession(NodeKnown known, LinkSession& session) : node(std::move(known)), link(&session) {}

		PacketParseResult HandlePacket(auth::IncomingPacket& packet) override
		{
			received.push_back(ReadNumber(packet));
			return PacketParseResult::Pass;
		}

		void OnLost() override
		{
			++lost;
			link = nullptr;
		}

		void Send(const uint32 value) const
		{
			link->SendPacket([value](auth::OutgoingPacket& packet) { WriteNumber(packet, value); });
		}

		NodeKnown node;
		LinkSession* link;
		std::vector<uint32> received;
		int32 lost = 0;
	};

	/// A realm in one process, and a world node that reaches it through a wire.
	struct WorkerFixture : LinkTestLoop
	{
		std::function<GameTime()> clock = [this]() { return now; };
		MessageBus bus{ [this](std::function<void()> work) { asio::post(io, std::move(work)); }, clock, true };
		LinkPort port{ io, clock, 0, Loopback };
		std::unique_ptr<NodeServer> server = std::make_unique<NodeServer>(bus, port,
			[](LinkKind, const String&, const std::function<void(std::optional<LinkCredentials>)>& found) { found(MakeCredentials(1, "NODE", "PASSWORD")); }, clock, 10);
		std::vector<std::shared_ptr<TestSession>> sessions;

		/// Is sent as soon as a node is known.
		std::vector<uint32> greeting;
		std::unique_ptr<NodeLinks> links = std::make_unique<NodeLinks>(bus, port, clock, [this](const NodeKnown& known, LinkSession& link)
		{
			sessions.push_back(std::make_shared<TestSession>(known, link));
			for (const uint32 value : greeting)
			{
				sessions.back()->Send(value);
			}
			return sessions.back();
		});
		Wire hubWire{ io, port.GetPort() };
		Wire workerWire{ io, port.GetPort() };
		RealmLinks node{ io, clock };
		std::vector<uint32> received;
		std::vector<int32> events;
		int32 realmReplaced = 0;
		int32 hubLost = 0;
		int32 hubOrders = 0;

		WorkerFixture()
		{
			node.SetHandlers([this](auth::IncomingPacket&) { ++hubOrders; return PacketParseResult::Pass; }, [this](WorkerId, auth::IncomingPacket& packet)
			{
				received.push_back(ReadNumber(packet));
				return PacketParseResult::Pass;
			});
			node.workerLinked.connect([this](const WorkerId worker) { events.push_back(worker); });
			node.workerLost.connect([this](const WorkerId worker, const uint64 link)
			{
				events.push_back(-static_cast<int32>(worker));
				ReportLostWorker(node, worker, link);
			});
			node.realmReplaced.connect([this]() { ++realmReplaced; });
			node.hubLost.connect([this]() { ++hubLost; });
			server->AddWorker(LocalWorker, "127.0.0.1", workerWire.GetPort());
		}

		void Update() override
		{
			port.Update();
			if (server)
			{
				server->Update();
			}
			if (links)
			{
				links->Update();
			}
			node.Update();
		}

		void Login() { node.Login("127.0.0.1", hubWire.GetPort(), "NODE", HashOf("NODE", "PASSWORD")); }

		/// Both sides have sent something over the link.
		void LogInAndLink()
		{
			greeting = { 1000 };
			Login();
			REQUIRE(PassUntil([this]() { return received.size() == 1; }));
			received.clear();
			greeting.clear();
		}

		void SendFromNode(const uint32 value)
		{
			node.SendTo(LocalWorker, [value](auth::OutgoingPacket& packet) { WriteNumber(packet, value); });
		}
	};
}

TEST_CASE_METHOD(WorkerFixture, "What a worker sends before the node has connected arrives in order", "[node_links]")
{
	greeting = { 1, 2 };
	workerWire.SetBroken(true);
	Login();
	REQUIRE(PassUntil([&]() { return !sessions.empty() && !events.empty(); }));
	sessions[0]->Send(3);
	SendFromNode(7);
	Pass(constants::OneSecond * 3);
	CHECK(received.empty());
	workerWire.SetBroken(false);
	REQUIRE(ReconnectUntil([&]() { return received.size() == 3 && !sessions[0]->received.empty(); }));
	CHECK(received == std::vector<uint32>{ 1, 2, 3 });
	CHECK(sessions[0]->received == std::vector<uint32>{ 7 });
	CHECK(sessions[0]->node.name == "NODE");
	CHECK(sessions.size() == 1);
	CHECK(links->GetCount() == 1);
}

TEST_CASE_METHOD(WorkerFixture, "An interruption loses no save", "[node_links]")
{
	LogInAndLink();
	std::vector<uint32> expected(100);
	std::iota(expected.begin(), expected.end(), 0);
	for (const uint32 value : expected)
	{
		if (value == 50)
		{
			RunIdle();
			workerWire.Cut();
			hubWire.Cut();
		}
		SendFromNode(value);
	}
	REQUIRE(PassUntil([&]() { return sessions[0]->received.size() == 100; }));
	Pass(constants::OneSecond * 2);
	CHECK(sessions[0]->received == expected);
	CHECK(sessions[0]->lost == 0);
	CHECK(events == std::vector<int32>{ 1 });
	CHECK(realmReplaced == 0);
}

TEST_CASE_METHOD(WorkerFixture, "A link that is given up is replaced by a new one", "[node_links]")
{
	LogInAndLink();
	sessions[0]->Send(1);
	workerWire.SetBroken(true);
	RunIdle();
	received.clear();
	sessions[0]->Send(2);
	Pass(4750);
	CHECK(sessions[0]->lost == 0);
	Pass(constants::OneSecond);
	REQUIRE(sessions.size() == 2);
	CHECK(sessions[0]->lost == 1);
	CHECK(sessions[1]->node.node == sessions[0]->node.node);
	CHECK(sessions[1]->node.link != sessions[0]->node.link);

	// Nothing of the old link gets into the new one.
	workerWire.SetBroken(false);
	sessions[1]->Send(3);
	REQUIRE(PassUntil([&]() { return !received.empty(); }));
	CHECK(received == std::vector<uint32>{ 3 });
	Pass(constants::OneSecond * 40);
	CHECK(sessions.size() == 2);
	CHECK(sessions[1]->lost == 0);
	CHECK(events == std::vector<int32>{ 1, -1, 1 });
	CHECK(realmReplaced == 0);
}

TEST_CASE_METHOD(WorkerFixture, "A link that only the node has given up is lost for the worker", "[node_links]")
{
	LogInAndLink();
	ReportLostWorker(node, LocalWorker, sessions[0]->node.link);
	REQUIRE(PassUntil([&]() { return sessions.size() == 2; }));
	CHECK(sessions[0]->lost == 1);
	CHECK(links->GetCount() == 1);
	sessions[1]->Send(3);
	REQUIRE(PassUntil([&]() { return !received.empty(); }));
	CHECK(received == std::vector<uint32>{ 3 });
	CHECK(events == std::vector<int32>{ 1, -1, 1 });
}

TEST_CASE_METHOD(WorkerFixture, "A node that is gone is lost for the worker, even if the link works", "[node_links]")
{
	LogInAndLink();
	hubWire.SetBroken(true);
	RunIdle();
	Pass(5250);
	CHECK(sessions[0]->lost == 1);
	CHECK(links->GetCount() == 0);
	CHECK(server->GetCount() == 0);
	CHECK(hubLost == 1);
	CHECK(realmReplaced == 0);

	hubWire.SetBroken(false);
	REQUIRE(PassUntil([&]() { return sessions.size() == 2; }));
	CHECK(realmReplaced == 1);
	CHECK(sessions[1]->node.node != sessions[0]->node.node);
	CHECK(sessions[0]->lost == 1);
}

TEST_CASE_METHOD(WorkerFixture, "Hub and worker count a node that leaves as gone at once", "[node_links]")
{
	LogInAndLink();
	for (uint32 value = 0; value < 50; ++value)
	{
		SendFromNode(value);
	}
	bool hasLeft = false;
	node.Leave(constants::OneSecond * 5, [&]() { hasLeft = true; });
	const GameTime before = now;
	REQUIRE(PassUntil([&]() { return hasLeft && links->GetCount() == 0 && server->GetCount() == 0; }));
	CHECK(now - before < constants::OneSecond * 4);
	CHECK(sessions[0]->received.size() == 50);
	Pass(constants::OneSecond);
	CHECK(links->GetCount() == 0);
}

TEST_CASE_METHOD(WorkerFixture, "A node that leaves waits for the hub no longer than the limit, and takes no orders", "[node_links]")
{
	LogInAndLink();
	const InstanceId id;
	const auto sendInstance = [&]()
	{
		node.SendToHub([&id](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::world_realm_packet::InstanceDestroyed);
			packet << id;
			packet.Finish();
		});
	};
	int32 left = 0;
	SECTION("The hub is silent")
	{
		hubWire.Freeze();
		hubWire.RefuseNew();
		sendInstance();
		node.Leave(constants::OneSecond * 5, [&]() { ++left; });
		Pass(4750);
		CHECK(left == 0);
		Pass(500);
	}
	SECTION("The hub still gives orders")
	{
		workerWire.SetBroken(true);
		RunIdle();
		SendFromNode(1);
		node.Leave(constants::OneSecond * 5, [&]() { ++left; });
		server->SendTimeOfDay(5, 0);
		Pass(constants::OneSecond);
		CHECK(left == 0);
		CHECK(hubOrders == 0);
		Pass(constants::OneSecond * 5);
	}
	CHECK(left == 1);
	CHECK(realmReplaced == 0);
}

TEST_CASE_METHOD(WorkerFixture, "A realm that stops says goodbye", "[node_links]")
{
	LogInAndLink();
	const GameTime stopped = now;
	links->Stop();
	CHECK(sessions[0]->lost == 1);
	CHECK(links->GetCount() == 0);

	// The node does not have to wait for the end of the link, and nobody links with this worker any more.
	REQUIRE(PassUntil([&]() { return events.size() >= 2; }));
	CHECK(events[1] == -1);
	CHECK(now - stopped < constants::OneSecond);
	Pass(constants::OneSecond);
	CHECK(sessions.size() == 1);
	CHECK(links->GetCount() == 0);
	server->Stop();
	const GameTime before = now;
	REQUIRE(PassUntil([&]() { return realmReplaced == 1; }));
	CHECK(now - before < constants::OneSecond);
}

TEST_CASE("A worker tells another hub which links it has", "[node_links]")
{
	struct Loop : LinkTestLoop
	{
		void Update() override {}
	};
	Loop loop;
	GameTime now = 0;
	MessageBus bus{ [&loop](std::function<void()> work) { asio::post(loop.io, std::move(work)); }, [&now]() { return now; }, true };
	LinkPort port{ loop.io, [&now]() { return now; }, 0, Loopback };
	NodeLinks links{ bus, port, [&now]() { return now; }, [](const NodeKnown& known, LinkSession& link) { return std::make_shared<TestSession>(known, link); } };
	std::vector<WorkerNodes> told;
	bus.Handle<WorkerNodes>(Endpoint::Service(ServiceId::Placement), [&told](Endpoint, const WorkerNodes& message) { told.push_back(message); });
	const auto know = [&bus](const NodeId node, const uint64 link)
	{
		bus.Send(Endpoint::Service(ServiceId::Placement), bus.GetWorker(), NodeKnown{ node, link, "NODE", "", 0, {} });
	};
	know(3, 30);
	know(4, 40);
	know(3, 31);
	loop.RunIdle();
	links.Report();
	loop.RunIdle();
	REQUIRE(told.size() == 1);
	CHECK(told[0].nodes == std::vector<std::pair<NodeId, uint64>>{ { 3, 31 }, { 4, 40 } });
	links.Stop();
	port.Stop();
}

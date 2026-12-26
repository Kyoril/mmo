// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// World nodes at the hub, over real connections on the loopback address. The clock is driven by the test.

#include "catch.hpp"

#include "realm_link/realm_links.h"
#include "realm_server/nodes/node_messages.h"
#include "realm_server/nodes/node_server.h"
#include "tests/realm_link_tests/link_test_net.h"

#include "asio/post.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <vector>

using namespace mmo;

namespace
{
	const String Password = "PASSWORD";
	constexpr Endpoint Placement = Endpoint::Service(ServiceId::Placement);

	InstanceId MakeId(const uint8 value)
	{
		std::array<uint8, 16> bytes{};
		bytes[0] = value;
		return InstanceId(bytes);
	}

	/// A report as a worker sends it to the hub.
	RemoteMessage MakeReport(const WorkerId worker, const NodeId node, const uint64 link)
	{
		RemoteMessage message{ MessageKind::Order, Endpoint::Worker(worker), Placement, MessageId::NodeLinkLost };
		io::VectorSink sink{ message.payload };
		io::Writer writer{ sink };
		NodeLinkLost{ node, link }.Write(writer);
		return message;
	}

	/// The way to a worker. Notes what the worker would be told.
	struct WorkerRoute final : IBusRoute
	{
		std::vector<NodeKnown> known;
		std::vector<NodeId> gone;

		[[nodiscard]] bool IsConnected() const override { return true; }

		void Send(const RemoteMessage& message) override
		{
			io::MemorySource source{ message.payload.data(), message.payload.data() + message.payload.size() };
			io::Reader reader{ source };
			if (message.id == MessageId::NodeKnown)
			{
				REQUIRE(known.emplace_back().Read(reader));
			}
			else if (message.id == MessageId::NodeGone)
			{
				NodeGone read;
				REQUIRE(read.Read(reader));
				gone.push_back(read.node);
			}
		}
	};

	/// A world node: its links, and what it was told.
	struct TestNode
	{
		TestNode(asio::io_service& io, const GameTime& now)
			: links(io, [&now]() { return now; })
		{
			links.SetHandlers([this](auth::IncomingPacket& packet)
			{
				orders.push_back(static_cast<uint8>(packet.GetId()));
				std::vector<uint8>& body = bodies.emplace_back();
				uint8 value = 0;
				while (packet >> io::read<uint8>(value))
				{
					body.push_back(value);
				}
				return PacketParseResult::Pass;
			}, nullptr);
			links.loggedIn.connect([this]() { ++logins; });
			links.adopted.connect([this]()
			{
				++adoptions;
				if (reports)
				{
					SendReport();
				}
			});
			links.realmReplaced.connect([this]() { ++realmReplaced; });
			links.hubLost.connect([this]() { ++hubLost; });
			links.workerLinked.connect([this](const WorkerId worker) { linked.push_back(worker); });
			links.workerLost.connect([this](const WorkerId worker, const uint64 link)
			{
				lostWorkers.push_back(worker);
				ReportLostWorker(links, worker, link, kept);
			});
		}

		void Login(const uint16 port, const String& name = "NODE", const String& publicAddress = "")
		{
			links.Login("127.0.0.1", port, name, HashOf(name, Password), publicAddress, publicAddress.empty() ? 0 : 8140);
		}

		void SendMaps(const std::vector<MapId>& maps, const uint32 capacity)
		{
			links.SendToHub([&maps, capacity](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::world_realm_packet::PropagateMapList);
				packet << io::write_dynamic_range<uint16>(maps) << io::write<uint32>(capacity);
				packet.Finish();
			});
		}

		/// Tells another hub what there is.
		void SendReport()
		{
			SendMaps({ 0, 3 }, 250);
			report.links = links.GetWorkerLinks();
			for (const NodeReport& part : report.Split())
			{
				links.SendToHub([&part](auth::OutgoingPacket& packet)
				{
					packet.Start(auth::world_realm_packet::NodeReport);
					part.Write(packet);
					packet.Finish();
				});
			}
		}

		void SendInstance(const uint8 opCode, const InstanceId& id)
		{
			links.SendToHub([opCode, &id](auth::OutgoingPacket& packet)
			{
				packet.Start(opCode);
				packet << id;
				packet.Finish();
			});
		}

		RealmLinks links;
		std::vector<uint8> orders;
		std::vector<std::vector<uint8>> bodies;
		std::vector<WorkerId> linked;
		std::vector<WorkerId> lostWorkers;

		/// What it keeps for every worker.
		std::vector<std::pair<uint64, CharacterStay>> kept;
		int32 logins = 0;
		int32 adoptions = 0;

		/// What it reports to another hub, besides its links, and whether it does so at once.
		NodeReport report;
		bool reports = true;
		int32 realmReplaced = 0;
		int32 hubLost = 0;
	};

	/// A hub that knows two workers.
	struct NodeFixture : LinkTestLoop
	{
		std::map<String, LinkCredentials> credentials;
		CredentialsLookup lookup = [this](const LinkKind kind, const String& name, const std::function<void(std::optional<LinkCredentials>)>& found)
		{
			const auto it = credentials.find(name);
			found(kind == LinkKind::Node && it != credentials.end() ? std::optional(it->second) : std::nullopt);
		};
		std::function<GameTime()> clock = [this]() { return now; };
		std::unique_ptr<MessageBus> bus;
		WorkerRoute first;
		WorkerRoute second;
		LinkPort port{ io, clock, 0, Loopback };
		std::unique_ptr<NodeServer> server;
		Wire wire{ io, port.GetPort() };
		std::vector<TestNode*> nodes;

		std::vector<NodeId> loggedIn;
		std::vector<NodeId> lost;
		std::vector<InstanceId> opened;
		std::vector<InstanceId> closed;
		std::vector<InstanceId> failed;
		std::map<NodeId, uint32> instances;
		std::vector<MapId> maps;
		uint32 capacity = 0;
		size_t knownAtHosting = 0;

		std::vector<NodeId> returned;
		std::vector<NodeId> reported;
		std::vector<std::pair<WorkerId, uint64>> linkedPairs;
		std::vector<std::pair<InstanceId, MapId>> instancesReturned;
		std::vector<std::array<uint64, 3>> left;
		std::vector<uint64> kept;

		explicit NodeFixture(const size_t maxNodes = 10)
		{
			for (const String name : { "NODE", "OTHER" })
			{
				credentials[name] = MakeCredentials(credentials.size() + 1, name, Password);
			}
			StartServer(maxNodes);
			server->AddWorker(1, "", 0);
			server->AddWorker(2, "127.0.0.1", 9);
		}

		/// Starts a hub, in place of an earlier one.
		void StartServer(const size_t maxNodes = 10, const NonceGenerator& generate = &game::GenerateNonce, const MemberNumbers& numbers = {}, const uint64 firstLink = 1)
		{
			server.reset();
			bus = std::make_unique<MessageBus>([this](std::function<void()> work) { asio::post(io, std::move(work)); }, clock, false);
			bus->SetHub();
			bus->AddWorkerRoute(1, first);
			bus->AddWorkerRoute(2, second);
			server = std::make_unique<NodeServer>(*bus, port, lookup, clock, maxNodes, generate, numbers, firstLink);
			server->loggedIn.connect([this](const LinkMember& node) { loggedIn.push_back(node.number); });
			server->lost.connect([this](const NodeId node) { lost.push_back(node); });
			server->shardOpened.connect([this](const InstanceId& id) { opened.push_back(id); });
			server->shardClosed.connect([this](const InstanceId& id) { closed.push_back(id); });
			server->shardFailed.connect([this](const InstanceId& id) { failed.push_back(id); });
			server->instanceCountChanged.connect([this](const NodeId node, const uint32 count) { instances[node] = count; });
			server->returned.connect([this](const LinkMember& node) { returned.push_back(node.number); });
			server->reported.connect([this](const NodeId node) { reported.push_back(node); });
			server->linked.connect([this](NodeId, const WorkerId worker, const uint64 link) { linkedPairs.emplace_back(worker, link); });
			server->instanceReturned.connect([this](NodeId, const InstanceId& id, const MapId map) { instancesReturned.emplace_back(id, map); });
			server->characterLeft.connect([this](NodeId, const WorkerId worker, const uint64 link, const KeptStay& stay) { left.push_back({ stay.character, worker, link }); });
			server->keptReturned.connect([this](NodeId, const KeptStay& stay) { kept.push_back(stay.character); });
			server->hostingChanged.connect([this](const NodeId, const std::vector<MapId>& hosted, const uint32 players)
			{
				maps = hosted;
				capacity = players;
				knownAtHosting = std::min(first.known.size(), second.known.size());
			});
		}

		/// The hub dies, and the next one knows its nodes.
		void ReplaceServer()
		{
			const std::vector<NodeId> known = loggedIn;
			server->Stop(false);
			StartServer(10, &game::GenerateNonce, { 50, [known](const String&, const uint64 number) { return std::ranges::find(known, number) != known.end(); } }, 1000);
			server->Gather();
			first = {};
			second = {};
			linkedPairs.clear();
		}

		/// A worker says which links it has.
		void Tell(const WorkerId worker, const std::vector<std::pair<NodeId, uint64>>& links)
		{
			RemoteMessage message{ MessageKind::Order, Endpoint::Worker(worker), Placement, MessageId::WorkerNodes };
			io::VectorSink sink{ message.payload };
			io::Writer writer{ sink };
			WorkerNodes{ links }.Write(writer);
			bus->Receive(message);
			RunIdle();
		}

		void Update() override
		{
			port.Update();
			if (server)
			{
				server->Update();
			}
			for (TestNode* const node : nodes)
			{
				node->links.Update();
			}
		}

		/// Lets a node log in and waits until it knows its workers.
		void LogIn(TestNode& node, const String& name = "NODE", const String& publicAddress = "")
		{
			nodes.push_back(&node);
			node.Login(wire.GetPort(), name, publicAddress);
			REQUIRE(PassUntil([&node]() { return node.linked.size() >= 2; }));
		}
	};
}

TEST_CASE_METHOD(NodeFixture, "A node gets a number, and every worker hears of it before anybody is placed there", "[node_server]")
{
	TestNode node{ io, now };
	node.links.loggedIn.connect([&node]() { node.SendMaps({ 0, 3 }, 250); });

	// What the services tell a new node is there before the first character can come.
	server->loggedIn.connect([this](const LinkMember& member) { server->SendTimeOfDayTo(member.number, 5); });
	size_t ordersAtLink = 0;
	node.links.workerLinked.connect([&](WorkerId) { ordersAtLink = node.orders.size(); });
	LogIn(node, "NODE", "node.example");
	REQUIRE(PassUntil([&]() { return capacity == 250; }));
	CHECK(maps == std::vector<MapId>{ 0, 3 });
	CHECK(ordersAtLink == 1);
	CHECK(knownAtHosting == 1);
	CHECK(instances == std::map<NodeId, uint32>{ { loggedIn[0], 0 } });
	REQUIRE(loggedIn.size() == 1);
	CHECK(first.known[0].node == loggedIn[0]);
	CHECK(first.known[0].name == "NODE");
	CHECK(first.known[0].address == "node.example");
	CHECK(first.known[0].port == 8140);

	const auto found = server->Find(loggedIn[0]);
	REQUIRE(found);
	CHECK(found->name == "NODE");
	CHECK(found->isDirect);
	CHECK(server->FindByName("NODE") == loggedIn[0]);
	CHECK_FALSE(server->FindByName("OTHER"));
	CHECK(server->FindRegistered(1) == loggedIn[0]);
	CHECK_FALSE(server->FindRegistered(2));
	CHECK(server->GetCount() == 1);
}

TEST_CASE_METHOD(NodeFixture, "A node that is removed is lost at once, the others stay", "[node_server]")
{
	TestNode node{ io, now };
	TestNode other{ io, now };
	LogIn(node);
	LogIn(other, "OTHER");
	server->Remove(loggedIn[0]);
	CHECK(lost == std::vector<NodeId>{ loggedIn[0] });
	CHECK_FALSE(server->Find(loggedIn[0]));
	CHECK(server->Find(loggedIn[1]));
	server->Remove(loggedIn[0]);
	CHECK(lost.size() == 1);
	RunIdle();
	CHECK(first.gone == std::vector<NodeId>{ loggedIn[0] });
}

TEST_CASE_METHOD(NodeFixture, "Each pair of node and worker has its own link number and secret", "[node_server]")
{
	TestNode node{ io, now };
	TestNode other{ io, now };
	LogIn(node);
	LogIn(other, "OTHER");
	RunIdle();
	REQUIRE(first.known.size() == 2);
	REQUIRE(second.known.size() == 2);
	const std::vector<NodeKnown> all{ first.known[0], first.known[1], second.known[0], second.known[1] };
	for (size_t i = 0; i < all.size(); ++i)
	{
		for (size_t j = i + 1; j < all.size(); ++j)
		{
			CHECK(all[i].link != all[j].link);
			CHECK(all[i].secret != all[j].secret);
		}
	}
	CHECK_FALSE(server->Find(loggedIn[0])->isDirect);
}

TEST_CASE_METHOD(NodeFixture, "A worker that comes later hears of all nodes, and the nodes of it", "[node_server]")
{
	TestNode node{ io, now };
	TestNode other{ io, now };
	LogIn(node);
	LogIn(other, "OTHER");

	WorkerRoute third;
	bus->AddWorkerRoute(3, third);
	server->AddWorker(3, "127.0.0.1", 9);
	REQUIRE(PassUntil([&]() { return node.linked.size() == 3 && other.linked.size() == 3; }));
	CHECK(third.known.size() == 2);
	CHECK(node.linked.back() == 3);
	CHECK(node.lostWorkers.empty());
	CHECK(first.known.size() == 2);

	server->RemoveWorker(3);
	REQUIRE(PassUntil([&]() { return !node.lostWorkers.empty(); }));
	CHECK(node.lostWorkers == std::vector<WorkerId>{ 3 });
}

TEST_CASE_METHOD(NodeFixture, "A node that returns within five seconds goes on", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	wire.SetBroken(true);
	RunIdle();
	server->RequestShard(loggedIn[0], MakeId(1), 3);
	node.SendInstance(auth::world_realm_packet::InstanceCreated, MakeId(2));
	Pass(constants::OneSecond * 2);
	wire.SetBroken(false);
	REQUIRE(ReconnectUntil([&]() { return !opened.empty() && !node.orders.empty(); }));
	CHECK(opened == std::vector<InstanceId>{ MakeId(2) });
	CHECK(instances[loggedIn[0]] == 1);
	CHECK(node.orders == std::vector<uint8>{ auth::realm_world_packet::CreateShard });
	CHECK(lost.empty());
	CHECK(loggedIn.size() == 1);
	CHECK(node.logins == 1);
	CHECK(node.realmReplaced == 0);
	CHECK(node.lostWorkers.empty());
}

TEST_CASE_METHOD(NodeFixture, "A node that stays away is lost once", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	RunIdle();

	SECTION("Five seconds after its connection was closed")
	{
		wire.SetBroken(true);
		RunIdle();
		Pass(4750);
		CHECK(lost.empty());
		Pass(250);
	}
	SECTION("Thirty seconds after it fell silent")
	{
		wire.Freeze();
		wire.RefuseNew();
		Pass(constants::OneSecond * 29);
		CHECK(lost.empty());
		Pass(constants::OneSecond * 18);
	}
	CHECK(lost == loggedIn);
	RunIdle();
	CHECK(first.gone == lost);
	CHECK(second.gone == lost);
	CHECK(server->GetCount() == 0);
	CHECK_FALSE(server->Find(loggedIn[0]));
	CHECK(node.hubLost == 1);
	CHECK(node.realmReplaced == 0);
}

TEST_CASE_METHOD(NodeFixture, "A restarted node replaces its predecessor at once", "[node_server]")
{
	auto old = std::make_unique<TestNode>(io, now);
	LogIn(*old);
	old->SendInstance(auth::world_realm_packet::InstanceCreated, MakeId(1));
	REQUIRE(PassUntil([&]() { return !opened.empty(); }));
	nodes.clear();
	wire.CutForWorker();

	TestNode restarted{ io, now };
	LogIn(restarted);
	REQUIRE(loggedIn.size() == 2);
	CHECK(lost == std::vector<NodeId>{ loggedIn[0] });
	CHECK(loggedIn[1] != loggedIn[0]);
	CHECK(server->GetCount() == 1);
	restarted.SendMaps({ 0 }, 1);
	REQUIRE(PassUntil([&]() { return capacity == 1; }));
	CHECK(instances[loggedIn[1]] == 0);
}

TEST_CASE_METHOD(NodeFixture, "A node of a hub that was restarted drops its world", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const auto isIdle = [this]() { return server->GetCount() == 0; };

	SECTION("The old hub crashed")
	{
		wire.SetBroken(true);
		RunIdle();
		REQUIRE(PassUntil(isIdle));
		StartServer();
		wire.SetBroken(false);
	}
	SECTION("The old hub said goodbye")
	{
		server->Stop();
		StartServer();
	}
	server->AddWorker(1, "", 0);
	REQUIRE(PassUntil([&]() { return node.logins == 2; }));
	CHECK(node.realmReplaced == 1);
	CHECK(node.lostWorkers.empty());
	REQUIRE(PassUntil([&]() { return node.linked.size() == 3; }));
	Pass(constants::OneSecond * 10);
	CHECK(server->GetCount() == 1);
}

TEST_CASE_METHOD(NodeFixture, "A lost link of a pair gets one new number and secret", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	RunIdle();
	const NodeKnown before = first.known[0];

	ReportLostWorker(node.links, 1, before.link);
	bus->Receive(MakeReport(1, before.node, before.link));
	REQUIRE(PassUntil([&]() { return node.linked.size() == 3; }));
	Pass(constants::OneSecond);
	REQUIRE(first.known.size() == 2);
	CHECK(first.known[1].node == before.node);
	CHECK(first.known[1].link != before.link);
	CHECK(first.known[1].secret != before.secret);
	CHECK(second.known.size() == 1);
	CHECK(node.linked == std::vector<WorkerId>{ 1, 2, 1 });
	CHECK(node.lostWorkers == std::vector<WorkerId>{ 1 });

	// Nobody can report the link of another pair.
	bus->Receive(MakeReport(2, before.node, first.known[1].link));
	Pass(constants::OneSecond);
	CHECK(first.known.size() == 2);
}

TEST_CASE_METHOD(NodeFixture, "The hub hears of every link and what a node keeps when it is over", "[node_server]")
{
	std::vector<std::pair<WorkerId, uint64>> links;
	std::vector<WorkerLinkReport> reports;
	std::vector<KeptStay> written;
	server->linked.connect([&links](NodeId, const WorkerId worker, const uint64 link) { links.emplace_back(worker, link); });
	server->linkReported.connect([&](NodeId, const WorkerLinkReport& report)
	{
		CHECK(links.size() == 3);
		reports.push_back(report);
	});
	server->keptWritten.connect([&written](NodeId, const KeptStay& kept) { written.push_back(kept); });

	TestNode node{ io, now };
	node.kept = { { 10, { 3, 1 } } };
	LogIn(node);
	REQUIRE(links.size() == 2);
	CHECK(links[0] == std::pair<WorkerId, uint64>(1, first.known[0].link));
	CHECK(links[1] == std::pair<WorkerId, uint64>(2, second.known[0].link));

	// The worker was faster than the node.
	bus->Receive(MakeReport(1, loggedIn[0], links[0].second));
	REQUIRE(PassUntil([&]() { return reports.size() == 1; }));
	CHECK(links.size() == 3);
	CHECK(reports[0].worker == 1);
	CHECK(reports[0].link == links[0].second);
	CHECK(reports[0].kept == node.kept);

	// Also if the worker is gone.
	server->RemoveWorker(2);
	REQUIRE(PassUntil([&]() { return reports.size() == 2; }));
	CHECK(reports[1].link == links[1].second);
	CHECK(links.size() == 3);

	node.links.SendToHub([](auth::OutgoingPacket& packet)
	{
		packet.Start(auth::world_realm_packet::KeptWritten);
		KeptStay{ 10, { 3, 1 } }.Write(packet);
		packet.Finish();
	});
	REQUIRE(PassUntil([&]() { return !written.empty(); }));
	CHECK(written[0].character == 10);
	CHECK(written[0].stay == CharacterStay{ 3, 1 });
}

TEST_CASE("More nodes than allowed are refused", "[node_server]")
{
	NodeFixture f{ 1 };
	TestNode node{ f.io, f.now };
	f.LogIn(node);
	TestNode other{ f.io, f.now };
	f.nodes.push_back(&other);
	other.Login(f.wire.GetPort(), "OTHER");
	f.Pass(constants::OneSecond * 12);
	CHECK(f.server->GetCount() == 1);
	CHECK(other.logins == 0);
	CHECK(f.lost.empty());
}

TEST_CASE_METHOD(NodeFixture, "Orders for a node arrive", "[node_server]")
{
	TestNode node{ io, now };
	server->loggedIn.connect([this](const LinkMember& member) { server->SendTimeOfDayTo(member.number, 5000); });
	LogIn(node);
	const NodeId id = loggedIn[0];
	const InstanceId shard = MakeId(7);
	server->RequestShard(id, shard, 3);
	server->CloseShard(id, shard);
	server->ForceCloseShard(id, shard);
	server->EndShard(id, shard);
	server->ResumeShard(id, shard);
	server->SendTimeOfDay(1000, 2000);
	server->SwitchSubsystem(game::subsystem::Pets, false);
	server->SwitchSubsystemOf(id, game::subsystem::Pets, true);
	server->StopNode(id);
	server->StopAll();
	REQUIRE(PassUntil([&]() { return node.orders.size() == 11; }));

	namespace op = auth::realm_world_packet;
	CHECK(node.orders == std::vector<uint8>{ op::TimeOfDay, op::CreateShard, op::ResetInstance, op::ResetInstance, op::EndShard, op::EndShard,
		op::TimeOfDay, op::SetSubsystemEnabled, op::SetSubsystemEnabled, op::Shutdown, op::Shutdown });
	CHECK(node.bodies[1].size() == 20);
	CHECK(node.bodies[1][0] == 7);
	CHECK(node.bodies[1][16] == 3);
	CHECK(node.bodies[2].back() == 0);
	CHECK(node.bodies[3].back() == 1);
	CHECK(node.bodies[4].back() == 1);
	CHECK(node.bodies[5].back() == 0);
	CHECK(node.bodies[7] == std::vector<uint8>{ game::subsystem::Pets, 0 });
	CHECK(node.bodies[8] == std::vector<uint8>{ game::subsystem::Pets, 1 });

	node.SendInstance(auth::world_realm_packet::ShardCreateFailed, shard);
	node.SendInstance(auth::world_realm_packet::InstanceCreated, shard);
	node.SendInstance(auth::world_realm_packet::InstanceDestroyed, shard);
	REQUIRE(PassUntil([&]() { return !closed.empty(); }));
	CHECK(failed == std::vector<InstanceId>{ shard });
	CHECK(opened == std::vector<InstanceId>{ shard });
	CHECK(instances[id] == 0);
}

TEST_CASE("Without random numbers a node gets no worker", "[node_server]")
{
	NodeFixture f;
	f.StartServer(10, [](game::NodeNonce&) { return false; });
	f.server->AddWorker(1, "", 0);
	TestNode node{ f.io, f.now };
	f.nodes.push_back(&node);
	node.Login(f.wire.GetPort());
	REQUIRE(f.PassUntil([&]() { return node.logins == 1; }));
	f.Pass(constants::OneSecond);
	CHECK(node.linked.empty());
	CHECK(f.first.known.empty());
}

TEST_CASE_METHOD(NodeFixture, "A link that node and worker know goes on at another hub", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const NodeId id = loggedIn[0];
	RunIdle();
	const uint64 firstLink = first.known[0].link;
	const uint64 secondLink = second.known[0].link;
	node.report.instances = { { MakeId(1), 0 }, { MakeId(2), 3 } };
	node.report.characters = { { 10, 1, { 3, 1 } }, { 11, 2, { 4, 1 } } };
	node.report.kept = { { 12, { 5, 1 } } };
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	server->AddReturnedWorker(2, "127.0.0.1", 9);

	const bool isWorkerFirst = GENERATE(false, true);
	if (isWorkerFirst)
	{
		Tell(1, { { id, firstLink } });
		Tell(2, { { id, secondLink } });
	}
	REQUIRE(PassUntil([&]() { return reported.size() == 1; }));
	if (!isWorkerFirst)
	{
		Tell(1, { { id, firstLink } });
		Tell(2, { { id, secondLink } });
	}
	CHECK(returned == std::vector<NodeId>{ id });
	CHECK(loggedIn.size() == 1);
	CHECK(maps == std::vector<MapId>{ 0, 3 });
	CHECK(instances[id] == 2);
	CHECK(instancesReturned == std::vector<std::pair<InstanceId, MapId>>{ { MakeId(1), 0 }, { MakeId(2), 3 } });
	CHECK(opened.empty());
	CHECK(linkedPairs == std::vector<std::pair<WorkerId, uint64>>{ { 1, firstLink }, { 2, secondLink } });
	CHECK(kept.empty());
	server->Open({});
	Pass(constants::OneSecond);

	CHECK(first.known.empty());
	CHECK(first.gone.empty());
	CHECK(node.linked == std::vector<WorkerId>{ 1, 2 });
	CHECK(node.lostWorkers.empty());
	CHECK(left.empty());
	CHECK(kept == std::vector<uint64>{ 12 });
	CHECK(server->FindByName("NODE") == id);

	// It is a link like any other: if it is lost, there is a new one.
	bus->Receive(MakeReport(1, id, firstLink));
	RunIdle();
	REQUIRE(first.known.size() == 1);
	CHECK(first.known[0].link >= 1000);
}

TEST_CASE_METHOD(NodeFixture, "A link only one side knows is replaced at another hub", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const NodeId id = loggedIn[0];
	RunIdle();
	const uint64 firstLink = first.known[0].link;
	const uint64 secondLink = second.known[0].link;
	node.report.characters = { { 10, 1, { 3, 1 } }, { 11, 2, { 4, 1 } } };
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	server->AddReturnedWorker(2, "127.0.0.1", 9);
	Tell(2, { { id, secondLink } });
	SECTION("The worker has given it up")
	{
		Tell(1, {});
	}
	SECTION("The worker gives it up right after its report")
	{
		Tell(1, { { id, firstLink } });
		bus->Receive(MakeReport(1, id, firstLink));
		RunIdle();
	}
	REQUIRE(PassUntil([&]() { return reported.size() == 1; }));
	REQUIRE(first.known.size() == 1);
	CHECK(first.known[0].node == id);
	CHECK(first.known[0].link >= 1000);
	CHECK(second.known.empty());
	CHECK(linkedPairs == std::vector<std::pair<WorkerId, uint64>>{ { 1, firstLink }, { 2, secondLink }, { 1, first.known[0].link } });

	// The node hears of it with the opening, and gives up the old one.
	CHECK(node.lostWorkers.empty());
	server->Open({});
	CHECK(left == std::vector<std::array<uint64, 3>>{ { 10, 1, firstLink } });
	REQUIRE(PassUntil([&]() { return node.linked.size() == 3; }));
	CHECK(node.lostWorkers == std::vector<WorkerId>{ 1 });
	CHECK(first.known.size() == 1);
}

TEST_CASE_METHOD(NodeFixture, "The node may lose a link right after its report", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const NodeId id = loggedIn[0];
	RunIdle();
	const uint64 firstLink = first.known[0].link;
	node.report.characters = { { 10, 1, { 3, 1 } } };
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	REQUIRE(PassUntil([&]() { return reported.size() == 1; }));
	ReportLostWorker(node.links, 1, firstLink);
	RunIdle();
	Tell(1, { { id, firstLink } });
	REQUIRE(first.known.size() == 1);
	CHECK(first.known[0].link >= 1000);
	server->Open({});
	CHECK(left == std::vector<std::array<uint64, 3>>{ { 10, 1, firstLink } });
}

TEST_CASE_METHOD(NodeFixture, "The characters of a worker that is gone are left on the node", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const NodeId id = loggedIn[0];
	RunIdle();
	const uint64 firstLink = first.known[0].link;
	const uint64 secondLink = second.known[0].link;
	node.report.characters = { { 10, 1, { 3, 1 } }, { 11, 2, { 4, 1 } } };
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	Tell(1, { { id, firstLink } });
	const bool isLate = GENERATE(false, true);
	if (isLate)
	{
		// The services do not wait for the node.
		server->Open({ id });
		CHECK(first.gone.empty());
	}
	REQUIRE(PassUntil([&]() { return reported.size() == 1; }));
	CHECK(linkedPairs == std::vector<std::pair<WorkerId, uint64>>{ { 1, firstLink }, { 2, secondLink } });
	if (!isLate)
	{
		CHECK(left.empty());
		CHECK(node.lostWorkers.empty());
		server->Open({});
	}
	CHECK(left == std::vector<std::array<uint64, 3>>{ { 11, 2, secondLink } });
	REQUIRE(PassUntil([&]() { return !node.lostWorkers.empty(); }));
	CHECK(node.lostWorkers == std::vector<WorkerId>{ 2 });
	CHECK(node.links.IsLinked(1));
	CHECK(first.known.empty());
}

TEST_CASE_METHOD(NodeFixture, "The workers hear which nodes do not come back", "[node_server]")
{
	loggedIn = { 3 };
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	server->AddReturnedWorker(2, "", 0);
	Tell(1, { { 3, 30 }, { 4, 40 } });
	Tell(2, { { 3, 31 } });
	CHECK(first.gone.empty());

	// The last hub had given up node 4 without telling the worker.
	server->Open({ 3 });
	RunIdle();
	CHECK(first.gone == std::vector<NodeId>{ 4 });
	CHECK(second.gone.empty());
	server->OnMissing(3);
	RunIdle();
	CHECK(first.gone == std::vector<NodeId>{ 4, 3 });
	CHECK(second.gone == std::vector<NodeId>{ 3 });
}

TEST_CASE_METHOD(NodeFixture, "New workers and nodes are linked while others come back", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const NodeId id = loggedIn[0];
	RunIdle();
	const uint64 firstLink = first.known[0].link;
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	server->AddWorker(2, "127.0.0.1", 9);
	Tell(1, { { id, firstLink } });

	TestNode other{ io, now };
	nodes.push_back(&other);
	other.Login(wire.GetPort(), "OTHER");
	REQUIRE(PassUntil([&]() { return reported.size() == 1 && other.logins == 1; }));
	RunIdle();
	REQUIRE(first.known.size() == 1);
	CHECK(first.known[0].name == "OTHER");
	CHECK(second.known.size() == 2);
	CHECK(other.linked.empty());
	server->Open({});
	REQUIRE(PassUntil([&]() { return other.linked.size() == 2 && node.linked.size() == 3; }));
	CHECK(node.linked == std::vector<WorkerId>{ 1, 2, 2 });
	CHECK(node.lostWorkers == std::vector<WorkerId>{ 2 });
}

TEST_CASE_METHOD(NodeFixture, "A node that has not reported yet keeps its links, and reports only once", "[node_server]")
{
	TestNode node{ io, now };
	LogIn(node);
	const NodeId id = loggedIn[0];
	RunIdle();
	const uint64 firstLink = first.known[0].link;
	node.reports = false;
	ReplaceServer();
	server->AddReturnedWorker(1, "", 0);
	Tell(1, { { id, firstLink } });
	REQUIRE(PassUntil([&]() { return node.adoptions == 1; }));
	server->Open({ id });
	RunIdle();
	CHECK(node.lostWorkers.empty());

	node.SendReport();
	REQUIRE(PassUntil([&]() { return reported.size() == 1; }));
	node.SendReport();
	RunIdle();
	CHECK(reported.size() == 1);
}

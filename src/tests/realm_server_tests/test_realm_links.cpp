// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Hub and workers over real connections on the loopback address. The clock of the links is driven by the test,
// so that half a minute without a connection takes no time.

#include "catch.hpp"

#include "realm_server/database.h"
#include "realm_server/messaging/hub_connector.h"
#include "realm_server/messaging/hub_server.h"
#include "realm_server/messaging/peer_links.h"
#include "tests/realm_link_tests/link_test_net.h"

#include "asio/io_service.hpp"
#include "asio/ip/tcp.hpp"
#include "asio/post.hpp"
#include "asio/write.hpp"
#include "auth_protocol/auth_connection.h"
#include "auth_protocol/srp_server.h"
#include "base/constants.h"
#include "base/sha1.h"
#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <memory>
#include <vector>

using namespace mmo;

namespace
{
	struct Note
	{
		static constexpr MessageId Id = static_cast<MessageId>(60001);
		uint32 number = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint32>(number); }
		[[nodiscard]] bool Read(io::Reader& reader) { return reader >> io::read<uint32>(number); }
	};

	struct Question
	{
		static constexpr MessageId Id = static_cast<MessageId>(60002);
		using Answer = Note;

		void Write(io::Writer&) const {}
		[[nodiscard]] bool Read(io::Reader&) { return true; }
	};

	struct Letter
	{
		static constexpr MessageId Id = static_cast<MessageId>(60003);
		String text;

		void Write(io::Writer& writer) const { writer << io::write_dynamic_range<uint32>(text); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read_container<uint32>(text)); }
	};

	const Endpoint Directory = Endpoint::Service(ServiceId::Directory);
	const String Password = "PASSWORD";

	struct WorkerDatabase final : IWorkerDatabase
	{
		std::map<String, WorkerAuthData> workers;

		void Add(const uint64 id, const String& name)
		{
			const LinkCredentials credentials = MakeCredentials(id, name, Password);
			workers[name] = { id, name, credentials.s, credentials.v };
		}

		std::optional<WorkerAuthData> GetWorkerAuthData(const String name) override
		{
			const auto it = workers.find(name);
			return it != workers.end() ? std::optional(it->second) : std::nullopt;
		}

		std::optional<WorkerCreationResult> CreateWorker(const String&, const String&, const String&) override { return std::nullopt; }
	};

	struct LinkFixture;

	/// A worker process: a bus and its link to the hub.
	struct TestWorker
	{
		explicit TestWorker(LinkFixture& f, const String& name = "WORKER1", const String& password = Password, uint16 loginPort = 0, const String& address = "127.0.0.1");

		MessageBus bus;
		LinkPort port;
		PeerLinks links;

		/// On the way of the other workers to this one.
		Wire peerWire;
		HubConnector connector;
		std::vector<WorkerId> ready;
		int32 hubLost = 0;
		int32 hubReplaced = 0;
		std::vector<uint32> received;
		std::vector<KnownPeer> known;
	};

	struct LinkFixture : LinkTestLoop
	{
		WorkerDatabase database;
		AsyncWorkerDatabase asyncDatabase{
			[this](uint64, std::function<void(IWorkerDatabase&)> work) { asio::post(io, [this, work = std::move(work)]() { work(database); }); },
			[this](const std::function<void()>& result) { asio::post(io, result); } };
		MessageBus bus{ [this](std::function<void()> work) { asio::post(io, std::move(work)); }, [this]() { return now; }, false };
		CredentialsLookup lookup = [this](LinkKind, const String& name, const std::function<void(std::optional<LinkCredentials>)>& found)
		{
			asyncDatabase.asyncRequest([found](const std::optional<WorkerAuthData>& data)
			{
				found(data ? std::optional(LinkCredentials{ data->id, data->name, data->s, data->v }) : std::nullopt);
			}, &IWorkerDatabase::GetWorkerAuthData, name);
		};
		LinkPort hubPort{ io, [this]() { return now; }, 0, Loopback };
		HubServer hub{ bus, hubPort, lookup, [this]() { return now; } };
		Wire wire{ io, hubPort.GetPort() };
		std::vector<TestWorker*> workers;

		/// What the hub signals, in order: the number of a worker that came, or its negative number when it is lost.
		std::vector<int32> signals;
		std::vector<std::pair<Endpoint, uint32>> received;

		/// Where the workers that came are reached.
		std::vector<String> places;

		LinkFixture()
		{
			database.Add(1, "WORKER1");
			database.Add(2, "WORKER2");
			bus.SetHub();
			hub.Open();
			hub.workerJoined.connect([this](const LinkMember& worker)
			{
				signals.push_back(static_cast<int32>(worker.number));
				places.push_back(worker.publicAddress);
			});
			hub.workerLost.connect([this](const WorkerId worker)
			{
				const std::vector<WorkerId> remaining = bus.GetWorkers();
				CHECK(std::ranges::find(remaining, worker) == remaining.end());
				signals.push_back(-static_cast<int32>(worker));
			});
			bus.Handle<Note>(Directory, [this](const Endpoint sender, const Note& note) { received.emplace_back(sender, note.number); });
		}

		void Update() override
		{
			hubPort.Update();
			hub.Update();
			for (TestWorker* const worker : workers)
			{
				worker->connector.Update();
				worker->port.Update();
				worker->links.Update();
			}
		}
	};

	TestWorker::TestWorker(LinkFixture& f, const String& name, const String& password, const uint16 loginPort, const String& address)
		: bus([&f](std::function<void()> work) { asio::post(f.io, std::move(work)); }, [&f]() { return f.now; }, false)
		, port(f.io, [&f]() { return f.now; }, 0, Loopback)
		, links(f.io, bus, port, [&f]() { return f.now; })
		, peerWire(f.io, port.GetPort())
		, connector(f.io, bus, [&f]() { return f.now; })
	{
		connector.ready.connect([this](const WorkerId self)
		{
			ready.push_back(self);
			CHECK(bus.GetWorker() == Endpoint::Worker(self));
			if (ready.size() == 1)
			{
				bus.Handle<Note>(bus.GetWorker(), [this](Endpoint, const Note& note) { received.push_back(note.number); });
			}
		});
		connector.hubLost.connect([this]() { ++hubLost; });
		connector.hubReplaced.connect([this]() { ++hubReplaced; });
		connector.peersChanged.connect([this](const std::vector<KnownPeer>& peers)
		{
			known = peers;
			links.SetPeers(peers);
		});
		connector.Login("127.0.0.1", loginPort ? loginPort : f.wire.GetPort(), name, HashOf(name, password), address, peerWire.GetPort());
		f.workers.push_back(this);
	}

	std::vector<uint32> CountTo(const uint32 last)
	{
		std::vector<uint32> numbers(last);
		for (uint32 i = 0; i < last; ++i)
		{
			numbers[i] = i + 1;
		}
		return numbers;
	}
}

TEST_CASE("A worker logs in and gets its number", "[realm_links]")
{
	LinkFixture f;
	TestWorker first{ f };
	REQUIRE(f.RunUntil([&]() { return !first.ready.empty(); }));
	TestWorker second{ f, "WORKER2" };
	REQUIRE(f.RunUntil([&]() { return !second.ready.empty() && f.signals.size() == 2; }));

	CHECK(first.ready == std::vector<WorkerId>{ 1 });
	CHECK(second.ready == std::vector<WorkerId>{ 2 });
	CHECK(f.signals == std::vector<int32>{ 1, 2 });
	CHECK(f.bus.GetWorkers() == std::vector<WorkerId>{ 1, 2 });

	second.bus.Send(second.bus.GetWorker(), Directory, Note{ 5 });
	f.bus.Send(Directory, Endpoint::Worker(1), Note{ 6 });
	REQUIRE(f.RunUntil([&]() { return !f.received.empty() && !first.received.empty(); }));
	CHECK(f.received == std::vector<std::pair<Endpoint, uint32>>{ { Endpoint::Worker(2), 5 } });
	CHECK(first.received == std::vector<uint32>{ 6 });
	CHECK(second.received.empty());
}

TEST_CASE("A worker that names no address is reached where it comes from", "[realm_links]")
{
	LinkFixture f;
	TestWorker first{ f, "WORKER1", Password, 0, "" };
	REQUIRE(f.RunUntil([&]() { return !first.ready.empty(); }));
	TestWorker second{ f, "WORKER2", Password, 0, "worker.example" };
	REQUIRE(f.RunUntil([&]() { return !first.known.empty() && !second.known.empty(); }));

	CHECK(f.places == std::vector<String>{ "127.0.0.1", "worker.example" });
	CHECK(second.known.front().address == "127.0.0.1");
	CHECK(first.known.front().address == "worker.example");
}

TEST_CASE("A worker that starts before the hub joins later", "[realm_links]")
{
	LinkFixture f;
	f.hub.Stop();
	TestWorker worker{ f };
	REQUIRE(f.PassUntil([&]() { return f.wire.connections >= 3; }));
	CHECK(worker.ready.empty());

	HubServer hub{ f.bus, f.hubPort, f.lookup, [&f]() { return f.now; } };
	REQUIRE(f.PassUntil([&]() { hub.Update(); return !worker.ready.empty(); }));
	CHECK(hub.GetCount() == 1);
	CHECK(worker.ready == std::vector<WorkerId>{ 1 });
	CHECK(worker.hubLost == 0);
	hub.Stop();
}

TEST_CASE("A worker that cannot prove its name stays outside", "[realm_links]")
{
	LinkFixture f;
	const String name = GENERATE(as<String>{}, "WORKER1", "STRANGER");
	TestWorker worker{ f, name, "WRONG" };
	REQUIRE(f.PassUntil([&]() { return f.wire.connections >= 2; }));
	CHECK(worker.ready.empty());
	CHECK(f.signals.empty());
	CHECK(worker.hubLost == 0);
	CHECK(f.bus.GetWorkers().empty());
}

TEST_CASE("Messages survive broken connections, once and in order", "[realm_links]")
{
	constexpr uint32 count = 1000;
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));

	for (uint32 i = 1; i <= count; ++i)
	{
		worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ i });
		f.bus.Send(Directory, Endpoint::Worker(1), Note{ i });
		if (i % 10 == 0)
		{
			f.io.poll();
			f.io.restart();
		}
		if (i % 130 == 0)
		{
			f.wire.Cut();
			// Some are sent while there is no connection, some after it came back.
			if (i % 260 == 0)
			{
				const uint32 before = f.wire.connections;
				REQUIRE(f.PassUntil([&]() { return f.wire.connections > before; }));
			}
		}
	}
	REQUIRE(f.PassUntil([&]() { return f.received.size() >= count && worker.received.size() >= count; }));
	f.Pass(constants::OneSecond * 3);

	std::vector<uint32> atHub;
	for (const auto& [sender, number] : f.received)
	{
		atHub.push_back(number);
	}
	CHECK(atHub == CountTo(count));
	CHECK(worker.received == CountTo(count));
	CHECK(f.wire.connections >= 5);
	CHECK(worker.ready.size() == 1);
	CHECK(worker.hubLost == 0);
	CHECK(f.signals == std::vector<int32>{ 1 });
}

TEST_CASE("A closed worker is lost after 5 seconds, a worker waits 30 seconds for its hub", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	CHECK(f.hub.IsConnected(1));
	CHECK_FALSE(f.hub.IsConnected(2));
	f.wire.SetBroken(true);
	f.RunIdle();

	// Once a second.
	const uint32 attempts = f.wire.attempts;
	f.Pass(constants::OneSecond * 3);
	CHECK(f.wire.attempts <= attempts + 4);
	CHECK(f.signals == std::vector<int32>{ 1 });
	CHECK_FALSE(f.hub.IsConnected(1));
	CHECK(f.hub.Has(1));
	CHECK_FALSE(f.hub.Has(2));

	SECTION("The connection comes back in time")
	{
		// The next attempt comes within a second, so before the hub gives up. The clock stands still during the login.
		f.wire.SetBroken(false);
		worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ 7 });
		REQUIRE(f.ReconnectUntil([&]() { return !f.received.empty(); }));
		f.Pass(constants::OneSecond * 40);
		CHECK(f.signals == std::vector<int32>{ 1 });
		CHECK(worker.hubLost == 0);
		CHECK(worker.hubReplaced == 0);
		CHECK(worker.ready.size() == 1);
		CHECK(worker.connector.IsConnected());
		CHECK(f.hub.IsConnected(1));
	}

	SECTION("It comes back after the hub gave up")
	{
		f.Pass(constants::OneSecond);
		CHECK(f.hub.Has(1));
		f.Pass(constants::OneSecond * 2);
		CHECK(f.signals == std::vector<int32>{ 1, -1 });
		CHECK_FALSE(f.hub.Has(1));
		CHECK(worker.hubLost == 0);

		// The worker does not go on as if nothing had happened.
		f.wire.SetBroken(false);
		REQUIRE(f.PassUntil([&]() { return worker.hubReplaced > 0; }));
		f.Pass(constants::OneSecond * 5);
		CHECK(worker.hubLost == 1);
		CHECK(worker.hubReplaced == 1);
		CHECK_FALSE(worker.connector.IsConnected());
		CHECK(f.signals == std::vector<int32>{ 1, -1 });
	}

	SECTION("It does not come back")
	{
		int32 completed = 0;
		worker.bus.Request(worker.bus.GetWorker(), Directory, Question{}, [&completed](const std::optional<Note>& answer)
		{
			CHECK_FALSE(answer);
			++completed;
		}, constants::OneMinute * 10);
		f.Pass(constants::OneSecond * 25);
		CHECK(f.signals == std::vector<int32>{ 1, -1 });
		CHECK(worker.hubLost == 0);
		f.Pass(constants::OneSecond * 4);
		CHECK(worker.hubLost == 1);
		CHECK(completed == 1);

		// It stays, and goes on trying.
		const uint32 before = f.wire.attempts;
		f.PassSeconds(20);
		CHECK(f.wire.attempts >= before + 15);
		CHECK(worker.hubLost == 1);
		CHECK(worker.hubReplaced == 0);
		CHECK_FALSE(worker.connector.IsConnected());

		f.wire.SetBroken(false);
		f.Pass(constants::OneSecond * 40);
		CHECK(f.signals == std::vector<int32>{ 1, -1 });
		CHECK(worker.hubLost == 1);
		CHECK(worker.hubReplaced == 1);
		CHECK(worker.ready.size() == 1);
	}
}

TEST_CASE("A silent worker is held for 30 seconds", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));

	// It hangs: its connection stays open, but nothing comes.
	f.workers.clear();
	f.Pass(constants::OneSecond * 28);
	CHECK(f.signals == std::vector<int32>{ 1 });
	REQUIRE(f.PassUntil([&]() { return f.signals.size() == 2; }));
}

TEST_CASE("A connection without signs of life is replaced", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));

	// Quiet, but alive.
	f.Pass(constants::OneSecond * 60);
	REQUIRE(f.wire.connections == 1);

	f.wire.Freeze();
	worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ 7 });
	f.Pass(constants::OneSecond * 9);
	CHECK(f.wire.connections == 1);
	CHECK(f.received.empty());
	REQUIRE(f.PassUntil([&]() { return !f.received.empty(); }));
	CHECK(f.wire.connections == 2);
	CHECK(f.signals == std::vector<int32>{ 1 });
}

TEST_CASE("The worker comes back before the hub misses it", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));

	f.wire.CutForWorker();
	f.bus.Send(Directory, Endpoint::Worker(1), Note{ 1 });
	REQUIRE(f.PassUntil([&]() { return !worker.received.empty(); }));
	worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ 2 });
	f.Pass(constants::OneSecond * 40);
	CHECK(worker.received == std::vector<uint32>{ 1 });
	CHECK(f.received.size() == 1);
	CHECK(f.wire.connections == 2);
	CHECK(f.signals == std::vector<int32>{ 1 });
	CHECK(worker.hubLost == 0);
}

TEST_CASE("A worker speaks in its own name only", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	worker.bus.Send(Endpoint::Worker(2), Directory, Note{ 1 });
	worker.bus.Send(Endpoint::Service(ServiceId::Groups), Directory, Note{ 2 });
	worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ 3 });
	REQUIRE(f.RunUntil([&]() { return !f.received.empty(); }));
	CHECK(f.received == std::vector<std::pair<Endpoint, uint32>>{ { Endpoint::Worker(1), 3 } });
}

TEST_CASE("A hub that does not know the password is not trusted", "[realm_links]")
{
	/// Lets everybody in.
	struct FalseHub final : auth::IConnectionListener
	{
		std::shared_ptr<auth::Connection> connection;
		int32 proofs = 0;
		int32 greetings = 0;

		void connectionLost() override {}
		void connectionMalformedPacket() override {}
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			if (packet.GetId() == auth::realm_link_packet::LogonChallenge)
			{
				BigNumber salt;
				salt.setRand(32 * 8);
				BigNumber verifier;
				verifier.setRand(32 * 8);
				SrpServer srp{ salt, verifier };
				connection->sendSinglePacket([challenge = srp.GenerateChallenge()](auth::OutgoingPacket& answer)
				{
					answer.Start(auth::realm_link_packet::LogonChallenge);
					answer << io::write<uint8>(auth::auth_result::Success) << io::write_range(challenge.B.asByteArray(32)) << io::write_range(challenge.s.asByteArray(32));
					answer.Finish();
				});
			}
			else if (packet.GetId() == auth::realm_link_packet::LogonProof)
			{
				++proofs;
				connection->sendSinglePacket([](auth::OutgoingPacket& answer)
				{
					answer.Start(auth::realm_link_packet::LogonProof);
					answer << io::write<uint8>(auth::auth_result::Success) << io::write_range(SHA1Hash{});
					answer.Finish();
				});
			}
			else
			{
				++greetings;
			}
			return PacketParseResult::Pass;
		}
	};

	LinkFixture f;
	FalseHub falseHub;
	auth::Server server{ f.io, 0, [](asio::io_service& service) { return auth::Connection::create(service, nullptr); }, Loopback };
	server.connected().connect([&falseHub](const std::shared_ptr<auth::Connection>& connection)
	{
		falseHub.connection = connection;
		connection->setListener(falseHub);
		connection->startReceiving();
	});
	server.startAccept();

	TestWorker worker{ f, "WORKER1", Password, server.GetPort() };
	REQUIRE(f.RunUntil([&]() { return falseHub.proofs > 0; }));
	f.RunIdle();
	CHECK(falseHub.greetings == 0);
	CHECK(worker.ready.empty());
	falseHub.connection->resetListener();
}

TEST_CASE("A message that is too large is left out and the link stays", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	int32 letters = 0;
	f.bus.Handle<Letter>(Directory, [&letters](Endpoint, const Letter&) { ++letters; });

	worker.bus.Send(worker.bus.GetWorker(), Directory, Letter{ String(RemoteMessage::MaxPayloadSize * 3, 'a') });
	worker.bus.Send(worker.bus.GetWorker(), Directory, Letter{ String(RemoteMessage::MaxPayloadSize / 2, 'a') });
	worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ 1 });
	REQUIRE(f.RunUntil([&]() { return !f.received.empty(); }));
	CHECK(letters == 1);
	CHECK(f.wire.connections == 1);
}

TEST_CASE("A new process with the name of an old one takes its place", "[realm_links]")
{
	LinkFixture f;
	TestWorker old{ f };
	REQUIRE(f.RunUntil([&]() { return !old.ready.empty(); }));
	const bool isStillConnected = GENERATE(true, false);
	if (!isStillConnected)
	{
		f.workers.clear();
		old.connector.Stop();
		old.links.Stop();
		f.RunIdle();
	}

	f.bus.Send(Directory, Endpoint::Worker(1), Note{ 1 });
	TestWorker successor{ f };
	REQUIRE(f.PassUntil([&]() { return !successor.ready.empty() && f.signals.size() >= 3; }));
	f.Pass(constants::OneSecond * 3);
	CHECK(f.signals == std::vector<int32>{ 1, -1, 2 });
	CHECK(successor.ready == std::vector<WorkerId>{ 2 });
	CHECK(successor.received.empty());
	CHECK(f.bus.GetWorkers() == std::vector<WorkerId>{ 2 });
	CHECK(old.hubReplaced == (isStillConnected ? 1 : 0));
}

TEST_CASE("Another hub is not the one the worker knows", "[realm_links]")
{
	LinkFixture f;
	LinkPort otherPort{ f.io, [&f]() { return f.now; }, 0, Loopback };
	HubServer other{ f.bus, otherPort, f.lookup, [&f]() { return f.now; } };
	// The worker reaches the first hub, and after a cut the other one, as after a restart of the hub.
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));

	f.wire.SetTarget(otherPort.GetPort());
	f.wire.Cut();
	REQUIRE(f.PassUntil([&]() { return worker.hubReplaced > 0; }));
	CHECK(worker.hubLost == 1);
	CHECK(worker.ready.size() == 1);
	other.Stop();
}

TEST_CASE("Whoever is not logged in cannot send messages", "[realm_links]")
{
	struct Listener final : auth::IConnectionListener
	{
		int32 lost = 0;
		std::vector<uint8> results;
		void connectionLost() override { ++lost; }
		void connectionMalformedPacket() override {}
		PacketParseResult connectionPacketReceived(auth::IncomingPacket& packet) override
		{
			uint8 result = 0;
			packet >> io::read<uint8>(result);
			results.push_back(result);
			return PacketParseResult::Pass;
		}
	};

	LinkFixture f;
	Listener listener;
	const auto connection = auth::Connection::create(f.io, &listener);
	connection->getSocket().connect({ Loopback, f.hubPort.GetPort() });
	connection->startReceiving();

	SECTION("A message closes the connection")
	{
		connection->sendSinglePacket([](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::Message);
			packet << io::write<uint64>(1);
			RemoteMessage{ MessageKind::Order, Endpoint::Worker(1), Directory, Note::Id, 0, { 1, 0, 0, 0 } }.Write(packet);
			packet.Finish();
		});
		CHECK(f.RunUntil([&]() { return listener.lost == 1; }));
	}

	SECTION("Another protocol version is refused")
	{
		const int32 difference = GENERATE(-1, 1);
		const bool isAuth = GENERATE(true, false);
		connection->sendSinglePacket([difference, isAuth](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::LogonChallenge);
			packet
				<< io::write<uint8>(LinkKind::Worker)
				<< io::write<uint32>(auth::ProtocolVersion + (isAuth ? difference : 0))
				<< io::write<uint32>(game::ProtocolVersion + (isAuth ? 0 : difference))
				<< io::write_dynamic_range<uint8>(String("WORKER1"));
			packet.Finish();
		});
		CHECK(f.RunUntil([&]() { return listener.lost == 1; }));
		CHECK(listener.results == std::vector<uint8>{ static_cast<uint8>(difference < 0 ? auth::auth_result::FailVersionUpdate : auth::auth_result::FailVersionInvalid) });
	}

	SECTION("Silence closes it as well")
	{
		f.RunIdle();
		f.Pass(constants::OneSecond * 14);
		CHECK(listener.lost == 0);
		f.Pass(constants::OneSecond * 2);
		CHECK(f.RunUntil([&]() { return listener.lost == 1; }));
	}

	CHECK(f.received.empty());
	CHECK(f.signals.empty());
}

TEST_CASE("Hub and workers end when they are stopped", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	SECTION("Connected")
	{
		REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	}
	SECTION("While logging in")
	{
		f.io.poll();
		f.io.restart();
	}

	f.signals.clear();
	worker.connector.Stop();
	worker.links.Stop();
	worker.port.Stop();
	worker.peerWire.Stop();
	f.hub.Stop();
	f.hubPort.Stop();
	f.wire.Stop();
	f.io.run_for(std::chrono::seconds(10));
	CHECK(f.io.stopped());
	CHECK(f.signals.empty());
	CHECK(worker.hubLost == 0);
}

namespace
{
	/// Three workers that know each other through the hub.
	struct PeerFixture : LinkFixture
	{
		TestWorker first{ *this };
		std::unique_ptr<TestWorker> second;
		std::unique_ptr<TestWorker> third;

		PeerFixture()
		{
			database.Add(3, "WORKER3");
			REQUIRE(RunUntil([this]() { return !first.ready.empty(); }));
			second = std::make_unique<TestWorker>(*this, "WORKER2");
			REQUIRE(RunUntil([this]() { return !second->ready.empty(); }));
			third = std::make_unique<TestWorker>(*this, "WORKER3");
			REQUIRE(PassUntil([this]() { return AreAllLinked(); }));
		}

		[[nodiscard]] bool AreAllLinked() const
		{
			return std::ranges::all_of(workers, [](const TestWorker* const worker) { return worker->bus.GetWorkers() == std::vector<WorkerId>{ 1, 2, 3 }; });
		}
	};
}

TEST_CASE_METHOD(PeerFixture, "Workers are connected with each other", "[realm_links]")
{
	for (TestWorker* const sender : workers)
	{
		for (WorkerId receiver = 1; receiver <= 3; ++receiver)
		{
			sender->bus.Send(sender->bus.GetWorker(), Endpoint::Worker(receiver), Note{ sender->bus.GetWorker().GetWorker() });
		}
	}
	for (TestWorker* const receiver : workers)
	{
		CHECK(RunUntil([receiver]() { return receiver->received.size() == 3; }));
		std::ranges::sort(receiver->received);
		CHECK(receiver->received == std::vector<uint32>{ 1, 2, 3 });
	}

	// The one with the higher number connects.
	CHECK(first.peerWire.connections == 2);
	CHECK(second->peerWire.connections == 1);
	CHECK(third->peerWire.connections == 0);

	Pass(constants::OneSecond * 60);
	CHECK(first.peerWire.connections == 2);
	CHECK(AreAllLinked());
}

TEST_CASE_METHOD(PeerFixture, "A broken link between workers comes back without what was sent meanwhile", "[realm_links]")
{
	const bool isFrozen = GENERATE(false, true);
	std::vector<Endpoint> asked;
	first.bus.Answer<Question>(first.bus.GetWorker(), [&asked](const Endpoint sender, const Question&, const std::function<void(Note)>&) { asked.push_back(sender); });
	int32 completed = 0;
	const auto ask = [this, &completed]()
	{
		second->bus.Request(second->bus.GetWorker(), Endpoint::Worker(1), Question{}, [&completed](const std::optional<Note>& answer)
		{
			CHECK_FALSE(answer);
			++completed;
		}, constants::OneSecond * 1000);
	};
	ask();
	REQUIRE(RunUntil([&asked]() { return asked.size() == 1; }));

	if (isFrozen)
	{
		first.peerWire.Freeze();
		first.peerWire.RefuseNew();
	}
	else
	{
		first.peerWire.SetBroken(true);
	}
	REQUIRE(PassUntil([this]() { return second->bus.GetWorkers() == std::vector<WorkerId>{ 2, 3 } && first.bus.GetWorkers() == std::vector<WorkerId>{ 1 }; }));

	// Two workers try it once a second.
	const uint32 before = first.peerWire.attempts;
	Pass(constants::OneSecond * 5);
	CHECK(first.peerWire.attempts <= before + 12);
	CHECK(RunUntil([&completed]() { return completed == 1; }));
	ask();
	CHECK(RunUntil([&completed]() { return completed == 2; }));
	second->bus.Send(second->bus.GetWorker(), Endpoint::Worker(1), Note{ 1 });

	first.peerWire.SetBroken(false);
	REQUIRE(PassUntil([this]() { return AreAllLinked(); }));
	second->bus.Send(second->bus.GetWorker(), Endpoint::Worker(1), Note{ 2 });
	first.bus.Send(first.bus.GetWorker(), Endpoint::Worker(2), Note{ 3 });
	CHECK(RunUntil([this]() { return !first.received.empty() && !second->received.empty(); }));
	CHECK(first.received == std::vector<uint32>{ 2 });
	CHECK(second->received == std::vector<uint32>{ 3 });
	CHECK(asked.size() == 1);
	CHECK(completed == 2);
	CHECK(signals == std::vector<int32>{ 1, 2, 3 });
}

TEST_CASE_METHOD(PeerFixture, "The worker that connects notices a broken link first", "[realm_links]")
{
	first.peerWire.CutForWorker();
	const uint32 before = first.peerWire.connections;
	REQUIRE(PassUntil([this, before]() { return first.peerWire.connections == before + 2 && AreAllLinked(); }));
	RunIdle();
	Pass(constants::OneSecond * 40);
	first.bus.Send(first.bus.GetWorker(), Endpoint::Worker(2), Note{ 1 });
	second->bus.Send(second->bus.GetWorker(), Endpoint::Worker(1), Note{ 2 });
	CHECK(RunUntil([this]() { return !first.received.empty() && !second->received.empty(); }));
	CHECK(first.peerWire.connections == before + 2);
}

TEST_CASE_METHOD(PeerFixture, "A lost worker is forgotten by the others", "[realm_links]")
{
	workers.pop_back();
	third->connector.Stop();
	third->links.Stop();
	third->peerWire.Stop();
	const std::vector<WorkerId> remaining{ 1, 2 };
	CHECK(PassUntil([&]() { return first.bus.GetWorkers() == remaining && second->bus.GetWorkers() == remaining; }));
	Pass(constants::OneSecond * 32);
	CHECK(signals == std::vector<int32>{ 1, 2, 3, -3 });

	// Its successor has a new number, and all the links again.
	TestWorker successor{ *this, "WORKER3" };
	const std::vector<WorkerId> all{ 1, 2, 4 };
	CHECK(PassUntil([&]() { return first.bus.GetWorkers() == all && second->bus.GetWorkers() == all && successor.bus.GetWorkers() == all; }));
}

TEST_CASE("A worker that only the hub lost is cut off from the others as well", "[realm_links]")
{
	LinkFixture f;
	Wire ownWire{ f.io, f.hubPort.GetPort() };
	TestWorker first{ f };
	REQUIRE(f.RunUntil([&]() { return !first.ready.empty(); }));
	TestWorker second{ f, "WORKER2", Password, ownWire.GetPort() };
	const auto areLinked = [&]() { return first.bus.GetWorkers().size() == 2 && second.bus.GetWorkers().size() == 2; };
	REQUIRE(f.PassUntil(areLinked));

	ownWire.SetBroken(true);
	f.Pass(constants::OneSecond * 3);
	CHECK(areLinked());

	// Its characters are given to others now.
	REQUIRE(f.PassUntil([&]() { return f.signals == std::vector<int32>{ 1, 2, -2 }; }));
	CHECK(f.RunUntil([&]() { return first.bus.GetWorkers() == std::vector<WorkerId>{ 1 }; }));
	f.Pass(constants::OneSecond * 10);
	CHECK(first.bus.GetWorkers() == std::vector<WorkerId>{ 1 });
}

TEST_CASE("Only peers that know the secret are linked", "[realm_links]")
{
	LinkFixture f;
	const auto post = [&f](std::function<void()> work) { asio::post(f.io, std::move(work)); };
	const auto now = [&f]() { return f.now; };
	MessageBus lowBus{ post, now, false, 1 };
	MessageBus highBus{ post, now, false, 2 };
	LinkPort lowPort{ f.io, now, 0, Loopback };
	LinkPort highPort{ f.io, now, 0, Loopback };
	PeerLinks low{ f.io, lowBus, lowPort, now };
	PeerLinks high{ f.io, highBus, highPort, now };
	Wire wire{ f.io, lowPort.GetPort() };
	std::vector<uint32> received;
	lowBus.Handle<Note>(Endpoint::Worker(1), [&received](Endpoint, const Note& note) { received.push_back(note.number); });

	game::NodeKey secret{};
	secret[0] = 1;
	game::NodeKey other = secret;
	other[31] = 1;
	const auto pass = [&](const std::function<bool()>& condition)
	{
		return f.PassUntil([&]()
		{
			low.Update();
			high.Update();
			return condition();
		});
	};
	const auto areLinked = [&]() { return lowBus.GetWorkers().size() == 2 && highBus.GetWorkers().size() == 2; };
	high.SetPeers({ { 1, "127.0.0.1", wire.GetPort(), secret } });

	SECTION("One side has another secret")
	{
		low.SetPeers({ { 2, "127.0.0.1", 1, other } });
	}
	SECTION("One side does not know the other")
	{
		low.SetPeers({ { 3, "127.0.0.1", 1, secret } });
	}

	REQUIRE(pass([&]() { return wire.connections >= 3; }));
	CHECK(lowBus.GetWorkers().size() == 1);
	CHECK(highBus.GetWorkers().size() == 1);

	low.SetPeers({ { 2, "127.0.0.1", 1, secret } });
	REQUIRE(pass(areLinked));
	highBus.Send(Endpoint::Worker(3), Endpoint::Worker(1), Note{ 1 });
	highBus.Send(Directory, Endpoint::Worker(1), Note{ 2 });
	highBus.Send(Endpoint::Worker(2), Endpoint::Worker(1), Note{ 3 });
	CHECK(pass([&]() { return !received.empty(); }));
	CHECK(received == std::vector<uint32>{ 3 });

	// The same list again changes nothing, one without the peer ends the link.
	const uint32 connections = wire.connections;
	high.SetPeers({ { 1, "127.0.0.1", wire.GetPort(), secret } });
	f.RunIdle();
	CHECK(areLinked());
	CHECK(wire.connections == connections);
	low.SetPeers({});
	CHECK(lowBus.GetWorkers().size() == 1);
	CHECK(pass([&]() { return highBus.GetWorkers().size() == 1; }));
}

TEST_CASE("A hub without numbers left refuses new workers", "[realm_links]")
{
	LinkFixture f;
	f.hub.Stop();
	HubServer full{ f.bus, f.hubPort, f.lookup, [&f]() { return f.now; }, &game::GenerateNonce, { 65534 } };
	std::vector<WorkerId> joined;
	full.workerJoined.connect([&joined](const LinkMember& worker) { joined.push_back(static_cast<WorkerId>(worker.number)); });
	TestWorker last{ f };
	REQUIRE(f.RunUntil([&]() { return !last.ready.empty(); }));

	TestWorker tooMuch{ f, "WORKER2" };
	const uint32 before = f.wire.connections;
	REQUIRE(f.PassUntil([&]() { full.Update(); return f.wire.connections >= before + 3; }));
	CHECK(joined == std::vector<WorkerId>{ 65534 });
	CHECK(tooMuch.ready.empty());
	CHECK(f.bus.GetWorkers() == std::vector<WorkerId>{ 65534 });
	CHECK(last.hubLost == 0);
	full.Stop();
}

TEST_CASE("Without random numbers workers are not linked with each other", "[realm_links]")
{
	LinkFixture f;
	f.hub.Stop();
	HubServer poor{ f.bus, f.hubPort, f.lookup, [&f]() { return f.now; }, [](game::NodeNonce&) { return false; } };
	poor.Open();
	TestWorker first{ f };
	REQUIRE(f.RunUntil([&]() { return !first.ready.empty(); }));
	std::vector<size_t> announced;
	first.connector.peersChanged.connect([&announced](const std::vector<KnownPeer>& peers) { announced.push_back(peers.size()); });
	TestWorker second{ f, "WORKER2" };
	REQUIRE(f.RunUntil([&]() { return !second.ready.empty() && !announced.empty(); }));
	CHECK(std::ranges::all_of(announced, [](const size_t count) { return count == 0; }));
	poor.Stop();
}

TEST_CASE("Another hub takes a worker over, and its bus goes on", "[realm_links]")
{
	LinkFixture f;
	auto hub = std::make_unique<HubServer>(f.bus, f.hubPort, f.lookup, [&f]() { return f.now; });
	TestWorker worker{ f };
	std::vector<WorkerId> adopted;
	worker.connector.adopted.connect([&adopted, &worker](const WorkerId self)
	{
		CHECK_FALSE(worker.bus.AreServicesReachable());
		adopted.push_back(self);
	});
	REQUIRE(f.PassUntil([&]() { return worker.ready == std::vector<WorkerId>{ 1 }; }));
	f.RunIdle();
	CHECK_FALSE(worker.bus.AreServicesReachable());
	hub->Open();
	REQUIRE(f.RunUntil([&]() { return worker.bus.AreServicesReachable(); }));

	// Whoever comes later hears of it as well, and of the others.
	TestWorker second{ f, "WORKER2" };
	REQUIRE(f.PassUntil([&]() { return second.bus.AreServicesReachable() && worker.bus.GetWorkers().size() == 2; }));

	hub->Stop(false);
	hub.reset();
	hub = std::make_unique<HubServer>(f.bus, f.hubPort, f.lookup, [&f]() { return f.now; }, &game::GenerateNonce,
		MemberNumbers{ 9, [](const String& name, const uint64 number) { return name == "WORKER1" && number == 1; } });
	std::vector<uint64> taken;
	hub->workerAdopted.connect([&taken](const LinkMember& member)
	{
		CHECK(member.publicAddress == "127.0.0.1");
		taken.push_back(member.number);
	});
	REQUIRE(f.PassUntil([&]() { return adopted.size() == 1; }));
	CHECK(adopted == std::vector<WorkerId>{ 1 });
	CHECK(taken == std::vector<uint64>{ 1 });
	CHECK(worker.hubLost == 1);
	CHECK(worker.hubReplaced == 0);
	worker.bus.Send(Endpoint::Worker(1), Directory, Note{ 12 });
	REQUIRE(f.RunUntil([&]() { return f.received.size() == 1; }));

	// The second worker has not come back. That does not mean it is gone.
	f.RunIdle();
	CHECK_FALSE(worker.bus.AreServicesReachable());
	CHECK(worker.bus.GetWorkers().size() == 2);
	hub->Open();
	REQUIRE(f.RunUntil([&]() { return worker.bus.AreServicesReachable() && worker.known.empty(); }));
	CHECK(f.received.front() == std::pair{ Endpoint::Worker(1), 12u });
}

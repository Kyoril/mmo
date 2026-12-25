// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Hub and workers over real connections on the loopback address. The clock of the links is driven by the test,
// so that half a minute without a connection takes no time.

#include "catch.hpp"

#include "realm_server/messaging/hub_connector.h"
#include "realm_server/messaging/hub_server.h"

#include "asio/io_service.hpp"
#include "asio/ip/tcp.hpp"
#include "asio/post.hpp"
#include "asio/write.hpp"
#include "auth_protocol/auth_connection.h"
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

	const Endpoint Directory = Endpoint::Service(ServiceId::Directory);
	const asio::ip::address Loopback = asio::ip::address_v4::loopback();
	const String Password = "PASSWORD";

	SHA1Hash HashOf(const String& name, const String& password)
	{
		const String text = name + ":" + password;
		return sha1(text.data(), text.size());
	}

	struct WorkerDatabase final : IWorkerDatabase
	{
		std::map<String, WorkerAuthData> workers;

		void Add(const uint64 id, const String& name)
		{
			const SHA1Hash hash = HashOf(name, Password);
			BigNumber s;
			s.setRand(32 * 8);
			HashGeneratorSha1 generator;
			generator.update(reinterpret_cast<const char*>(s.asByteArray().data()), s.getNumBytes());
			generator.update(reinterpret_cast<const char*>(hash.data()), hash.size());
			const SHA1Hash xHash = generator.finalize();
			BigNumber x;
			x.setBinary(xHash.data(), xHash.size());
			workers[name] = { id, name, s.asHexStr(), constants::srp::g.modExp(x, constants::srp::N).asHexStr() };
		}

		std::optional<WorkerAuthData> GetWorkerAuthData(const String name) override
		{
			const auto it = workers.find(name);
			return it != workers.end() ? std::optional(it->second) : std::nullopt;
		}

		std::optional<WorkerCreationResult> CreateWorker(const String&, const String&, const String&) override { return std::nullopt; }
	};

	/// Stands between a worker and the hub, and can break the connection in every way a network does.
	class Wire
	{
	public:
		Wire(asio::io_service& io, const uint16 target)
			: m_io(io)
			, m_acceptor(io, asio::ip::tcp::endpoint(Loopback, 0))
			, m_target(Loopback, target)
		{
			Accept();
		}

		[[nodiscard]] uint16 GetPort() const { return m_port; }

		/// Breaks every connection. New ones are possible.
		void Cut()
		{
			for (const auto& pair : m_pairs)
			{
				Close(*pair);
			}
			m_pairs.clear();
		}

		/// Breaks every connection in a way that only the worker notices.
		void CutForWorker()
		{
			for (const auto& pair : m_pairs)
			{
				pair->isHalfOpen = true;
				asio::error_code error;
				pair->client.close(error);
			}
		}

		/// Refuses or allows new connections.
		void SetBroken(const bool isBroken)
		{
			m_isBroken = isBroken;
			if (isBroken)
			{
				Cut();
			}
		}

		/// Swallows everything from now on, while the connections stay open.
		void Freeze()
		{
			for (const auto& pair : m_pairs)
			{
				pair->isFrozen = true;
			}
		}

		void Stop()
		{
			Cut();
			m_acceptor.close();
		}

		/// Sets where new connections go.
		void SetTarget(const uint16 port) { m_target.port(port); }

		/// How many connections there were.
		uint32 connections = 0;

	private:
		struct Pair
		{
			explicit Pair(asio::io_service& io) : client(io), server(io) {}
			asio::ip::tcp::socket client;
			asio::ip::tcp::socket server;
			std::array<char, 4096> up{};
			std::array<char, 4096> down{};
			bool isFrozen = false;
			bool isHalfOpen = false;
		};

		static void Close(Pair& pair)
		{
			asio::error_code error;
			pair.client.close(error);
			pair.server.close(error);
		}

		void Accept()
		{
			auto pair = std::make_shared<Pair>(m_io);
			m_acceptor.async_accept(pair->client, [this, pair](const asio::error_code& error)
			{
				if (error)
				{
					return;
				}

				if (!m_isBroken)
				{
					++connections;
					asio::error_code connectError;
					pair->server.connect(m_target, connectError);
					if (!connectError)
					{
						m_pairs.push_back(pair);
						Forward(pair, pair->client, pair->server, pair->up);
						Forward(pair, pair->server, pair->client, pair->down);
					}
				}
				Accept();
			});
		}

		void Forward(const std::shared_ptr<Pair>& pair, asio::ip::tcp::socket& from, asio::ip::tcp::socket& to, std::array<char, 4096>& buffer)
		{
			from.async_read_some(asio::buffer(buffer), [this, pair, &from, &to, &buffer](const asio::error_code& error, const size_t size)
			{
				if (error)
				{
					if (!pair->isHalfOpen)
					{
						Close(*pair);
					}
					return;
				}

				if (pair->isFrozen)
				{
					Forward(pair, from, to, buffer);
					return;
				}

				asio::async_write(to, asio::buffer(buffer.data(), size), [this, pair, &from, &to, &buffer](const asio::error_code& writeError, size_t)
				{
					if (!writeError)
					{
						Forward(pair, from, to, buffer);
					}
				});
			});
		}

	private:
		asio::io_service& m_io;
		asio::ip::tcp::acceptor m_acceptor;
		asio::ip::tcp::endpoint m_target;
		uint16 m_port = m_acceptor.local_endpoint().port();
		std::vector<std::shared_ptr<Pair>> m_pairs;
		bool m_isBroken = false;
	};

	struct LinkFixture;

	/// A worker process: a bus and its link to the hub.
	struct TestWorker
	{
		explicit TestWorker(LinkFixture& f, const String& name = "WORKER1", const String& password = Password, uint16 port = 0);

		MessageBus bus;
		HubConnector connector;
		std::vector<WorkerId> ready;
		int32 hubLost = 0;
		std::vector<uint32> received;
	};

	struct LinkFixture
	{
		asio::io_service io;
		GameTime now = 1000000;
		WorkerDatabase database;
		AsyncWorkerDatabase asyncDatabase{
			[this](uint64, std::function<void(IWorkerDatabase&)> work) { asio::post(io, [this, work = std::move(work)]() { work(database); }); },
			[this](const std::function<void()>& result) { asio::post(io, result); } };
		MessageBus bus{ [this](std::function<void()> work) { asio::post(io, std::move(work)); }, [this]() { return now; }, false };
		HubServer hub{ io, bus, asyncDatabase, [this]() { return now; }, 0, Loopback };
		Wire wire{ io, hub.GetPort() };
		std::vector<TestWorker*> workers;

		/// What the hub signals, in order: the number of a worker that came, or its negative number when it is lost.
		std::vector<int32> signals;
		std::vector<std::pair<Endpoint, uint32>> received;

		LinkFixture()
		{
			database.Add(1, "WORKER1");
			database.Add(2, "WORKER2");
			bus.SetHub();
			hub.workerJoined.connect([this](const WorkerId worker, const String&) { signals.push_back(worker); });
			hub.workerLost.connect([this](const WorkerId worker)
			{
				const std::vector<WorkerId> remaining = bus.GetWorkers();
				CHECK(std::ranges::find(remaining, worker) == remaining.end());
				signals.push_back(-static_cast<int32>(worker));
			});
			bus.Handle<Note>(Directory, [this](const Endpoint sender, const Note& note) { received.emplace_back(sender, note.number); });
		}

		void Update()
		{
			hub.Update();
			for (TestWorker* const worker : workers)
			{
				worker->connector.Update();
			}
		}

		/// Runs the loop until the condition holds. The clock stands still.
		template<class Condition>
		[[nodiscard]] bool RunUntil(Condition condition)
		{
			const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
			while (!condition())
			{
				if (std::chrono::steady_clock::now() > end)
				{
					return false;
				}
				io.run_for(std::chrono::milliseconds(1));
				io.restart();
			}
			return true;
		}

		/// Runs what is there, for things that must not happen.
		void RunIdle()
		{
			for (int32 i = 0; i < 20; ++i)
			{
				io.run_for(std::chrono::milliseconds(1));
				io.restart();
			}
		}

		/// Lets time pass in small steps, with everything that happens meanwhile.
		void Pass(const GameTime duration)
		{
			for (GameTime passed = 0; passed < duration; passed += 250)
			{
				now += 250;
				Update();
				for (int32 i = 0; i < 3; ++i)
				{
					io.poll();
					io.restart();
				}
			}
			RunIdle();
		}

		/// Lets time pass until the condition holds.
		template<class Condition>
		[[nodiscard]] bool PassUntil(Condition condition)
		{
			for (int32 i = 0; i < 400 && !condition(); ++i)
			{
				now += 250;
				Update();
				io.run_for(std::chrono::milliseconds(2));
				io.restart();
			}
			return condition();
		}
	};

	TestWorker::TestWorker(LinkFixture& f, const String& name, const String& password, const uint16 port)
		: bus([&f](std::function<void()> work) { asio::post(f.io, std::move(work)); }, [&f]() { return f.now; }, false)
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
		connector.Login("127.0.0.1", port ? port : f.wire.GetPort(), name, HashOf(name, password), "10.0.0.1", 7000);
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

TEST_CASE("After thirty seconds without a connection both sides give up", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	f.wire.SetBroken(true);
	f.RunIdle();

	f.Pass(constants::OneSecond * 29);
	CHECK(f.signals == std::vector<int32>{ 1 });
	CHECK(worker.hubLost == 0);

	SECTION("The connection comes back in time")
	{
		f.wire.SetBroken(false);
		worker.bus.Send(worker.bus.GetWorker(), Directory, Note{ 7 });
		REQUIRE(f.PassUntil([&]() { return !f.received.empty(); }));
		f.Pass(constants::OneSecond * 40);
		CHECK(f.signals == std::vector<int32>{ 1 });
		CHECK(worker.hubLost == 0);
		CHECK(worker.ready.size() == 1);
	}

	SECTION("It does not")
	{
		f.Pass(constants::OneSecond * 2);
		CHECK(f.signals == std::vector<int32>{ 1, -1 });
		CHECK(worker.hubLost == 1);

		f.wire.SetBroken(false);
		f.Pass(constants::OneSecond * 40);
		CHECK(f.signals == std::vector<int32>{ 1, -1 });
		CHECK(worker.hubLost == 1);
	}
}

TEST_CASE("Only one side gave up: the worker does not go on as if nothing had happened", "[realm_links]")
{
	LinkFixture f;
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));
	f.wire.SetBroken(true);
	f.RunIdle();

	// The clock of the worker stood still meanwhile, as in a process that hung.
	f.workers.clear();
	f.Pass(constants::OneSecond * 31);
	REQUIRE(f.signals == std::vector<int32>{ 1, -1 });
	f.now -= constants::OneSecond * 20;
	f.workers.push_back(&worker);
	f.wire.SetBroken(false);
	REQUIRE(f.PassUntil([&]() { return worker.hubLost > 0; }));
	f.Pass(constants::OneSecond * 5);
	CHECK(worker.hubLost == 1);
	CHECK(f.signals == std::vector<int32>{ 1, -1 });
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

TEST_CASE("A new process with the name of an old one takes its place", "[realm_links]")
{
	LinkFixture f;
	auto old = std::make_unique<TestWorker>(f);
	REQUIRE(f.RunUntil([&]() { return !old->ready.empty(); }));
	const bool isStillConnected = GENERATE(true, false);
	if (!isStillConnected)
	{
		f.workers.clear();
		old->connector.Stop();
		old.reset();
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
	if (old)
	{
		CHECK(old->hubLost == 1);
	}
}

TEST_CASE("Another hub is not the one the worker knows", "[realm_links]")
{
	LinkFixture f;
	HubServer other{ f.io, f.bus, f.asyncDatabase, [&f]() { return f.now; }, 0, Loopback };
	// The worker reaches the first hub, and after a cut the other one, as after a restart of the hub.
	TestWorker worker{ f };
	REQUIRE(f.RunUntil([&]() { return !worker.ready.empty(); }));

	f.wire.SetTarget(other.GetPort());
	f.wire.Cut();
	REQUIRE(f.PassUntil([&]() { return worker.hubLost > 0; }));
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
	connection->getSocket().connect({ Loopback, f.hub.GetPort() });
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
	f.hub.Stop();
	f.wire.Stop();
	f.io.run_for(std::chrono::seconds(10));
	CHECK(f.io.stopped());
	CHECK(f.signals.empty());
	CHECK(worker.hubLost == 0);
}

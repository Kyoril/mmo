// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The login server names the worker a client connects to. A wrong choice fills one process while the others are idle, or
// sends players to an address where nobody listens.

#include "mock_database.h"
#include "recording_connection.h"

#include "base/timer_queue.h"
#include "binary_io/memory_source.h"
#include "login_server/player.h"
#include "login_server/player_manager.h"
#include "login_server/realm.h"
#include "login_server/realm_manager.h"
#include "login_server/realm_workers.h"

#include "asio/io_service.hpp"

#include <limits>

namespace mmo
{
	namespace
	{
		constexpr uint32 Unlimited = std::numeric_limits<uint32>::max();

		auth::RealmWorker MakeWorker(const char* const address, const uint32 players, const uint32 maxPlayers)
		{
			return { address, 8130, players, maxPlayers };
		}

		/// The addresses for the next accounts.
		std::vector<String> ChooseTimes(RealmWorkers& workers, const size_t count)
		{
			static uint64 account = 100;
			std::vector<String> chosen;
			for (size_t i = 0; i < count; ++i)
			{
				const std::optional<RealmAddress> address = workers.Choose(++account);
				chosen.push_back(address ? address->address : "nobody");
			}
			return chosen;
		}

		using Names = std::vector<String>;

		/// A realm and a player who asks for the realm list.
		struct RealmListFixture
		{
			asio::io_service ioService;
			TimerQueue timerQueue{ ioService };
			PlayerManager playerManager{ 16 };
			RealmManager realmManager{ 16 };
			HeldDatabase database;
			std::shared_ptr<RecordingConnection> playerConnection = std::make_shared<RecordingConnection>();
			std::shared_ptr<Player> player = std::make_shared<Player>(playerManager, realmManager, database.async, playerConnection, "127.0.0.1");
			std::shared_ptr<RecordingConnection> realmConnection;
			std::shared_ptr<Realm> realm;

			RealmListFixture()
			{
				player->SetAuthenticatedForTest(7);
				ConnectRealm();
			}

			void ConnectRealm()
			{
				if (realm)
				{
					realmManager.RealmDisconnected(*realm);
				}
				realmConnection = std::make_shared<RecordingConnection>();
				realm = std::make_shared<Realm>(realmManager, database.async, realmConnection, "127.0.0.1", timerQueue);
				realmManager.AddRealm(realm);
				realm->SetAuthenticatedForTest(1, "database.example", 1000);
			}

			static PacketParseResult Send(RecordingConnection& connection, const uint8 opCode, const std::string& body)
			{
				const std::string framed = framePacket(opCode, body);
				io::MemorySource source{ framed.data(), framed.data() + framed.size() };
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == ReceiveState::Complete);
				return connection.listener->connectionPacketReceived(packet);
			}

			PacketParseResult Tell(std::vector<auth::RealmWorker> workers, const size_t missing = 0)
			{
				std::string body;
				io::StringSink sink{ body };
				io::Writer writer{ sink };
				writer << auth::RealmWorkerList{ std::move(workers) };
				return Send(*realmConnection, auth::realm_login_packet::Workers, body.substr(0, body.size() - missing));
			}

			/// Gets the address of every realm in the list a player is sent.
			std::vector<RealmAddress> GetRealmList()
			{
				playerConnection->flushed.clear();
				REQUIRE(Send(*playerConnection, auth::client_login_packet::RealmList, "") == PacketParseResult::Pass);
				REQUIRE(playerConnection->flushed.size() == 1);

				const std::string& sent = playerConnection->flushed.front();
				io::MemorySource source{ sent.data(), sent.data() + sent.size() };
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == ReceiveState::Complete);
				uint16 count = 0;
				REQUIRE(packet >> io::read<uint16>(count));
				std::vector<RealmAddress> addresses(count);
				for (RealmAddress& address : addresses)
				{
					uint32 id = 0;
					String name;
					uint8 population = 0;
					uint32 players = 0;
					REQUIRE(packet >> io::read<uint32>(id) >> io::read_container<uint8>(name) >> io::read_container<uint8>(address.address) >> io::read<uint16>(address.port)
						>> io::read<uint8>(population) >> io::read<uint32>(players));
				}
				return addresses;
			}
		};

		using Addresses = std::vector<RealmAddress>;
	}

	TEST_CASE("The worker with the most room in proportion is chosen", "[realm_workers]")
	{
		RealmWorkers workers;
		CHECK_FALSE(workers.IsDistributed());
		workers.Set({ MakeWorker("small", 60, 500), MakeWorker("large", 100, 1000) });
		CHECK(workers.IsDistributed());
		CHECK(workers.Choose(1) == RealmAddress{ "large", 8130 });
	}

	TEST_CASE("Whoever was sent to a worker counts until the next report", "[realm_workers]")
	{
		RealmWorkers workers;
		workers.Set({ MakeWorker("a", 0, 100), MakeWorker("b", 0, 100) });
		CHECK(ChooseTimes(workers, 3) == Names{ "a", "b", "a" });
		workers.Set({ MakeWorker("a", 1, 100), MakeWorker("b", 0, 100) });
		CHECK(ChooseTimes(workers, 2) == Names{ "b", "a" });
	}

	TEST_CASE("An account that asks again counts once", "[realm_workers]")
	{
		// Clients get the list twice with every login. Counted twice, all of them would end up on the first worker.
		RealmWorkers workers;
		workers.Set({ MakeWorker("a", 0, 100), MakeWorker("b", 0, 100) });
		CHECK(workers.Choose(1)->address == "a");
		CHECK(workers.Choose(1)->address == "a");
		CHECK(workers.Choose(2)->address == "b");
		CHECK(workers.Choose(2)->address == "b");
		CHECK(workers.Choose(3)->address == "a");

		// After a report it starts anew.
		workers.Set({ MakeWorker("a", 2, 100), MakeWorker("b", 1, 100) });
		CHECK(workers.Choose(1)->address == "b");
		CHECK(workers.Choose(2)->address == "a");
	}

	TEST_CASE("A worker with a limit of 0 is never chosen", "[realm_workers]")
	{
		RealmWorkers workers;
		workers.Set({ MakeWorker("closed", 0, 0), MakeWorker("open", 90, 100) });
		CHECK(ChooseTimes(workers, 2) == Names{ "open", "open" });
		workers.Set({ MakeWorker("closed", 0, 0) });
		CHECK(ChooseTimes(workers, 1) == Names{ "nobody" });
		workers.Set({});
		CHECK(workers.IsDistributed());
		CHECK(ChooseTimes(workers, 1) == Names{ "nobody" });
	}

	TEST_CASE("Full workers are still named", "[realm_workers]")
	{
		RealmWorkers workers;
		workers.Set({ MakeWorker("fuller", 120, 100), MakeWorker("full", 100, 100) });
		CHECK(ChooseTimes(workers, 1) == Names{ "full" });
	}

	TEST_CASE("The largest limit does not overflow", "[realm_workers]")
	{
		RealmWorkers workers;
		workers.Set({ MakeWorker("full", Unlimited, Unlimited), MakeWorker("half", Unlimited / 2, Unlimited), MakeWorker("unlimited", 5000, Unlimited) });
		CHECK(ChooseTimes(workers, 2) == Names{ "unlimited", "unlimited" });
		workers.Set({ MakeWorker("full", Unlimited, Unlimited) });
		CHECK(ChooseTimes(workers, 3) == Names{ "full", "full", "full" });
	}

	TEST_CASE_METHOD(RealmListFixture, "The realm list names the worker to connect to", "[realm_workers]")
	{
		CHECK(GetRealmList() == Addresses{ { "database.example", 1000 } });

		REQUIRE(Tell({ MakeWorker("a", 5, 100), MakeWorker("b", 4, 100) }) == PacketParseResult::Pass);
		CHECK(GetRealmList() == Addresses{ { "b", 8130 } });
		CHECK(GetRealmList() == Addresses{ { "b", 8130 } });
		player->SetAuthenticatedForTest(8);
		CHECK(GetRealmList() == Addresses{ { "a", 8130 } });

		// Nobody could enter it.
		REQUIRE(Tell({}) == PacketParseResult::Pass);
		CHECK(GetRealmList().empty());

		ConnectRealm();
		CHECK(GetRealmList() == Addresses{ { "database.example", 1000 } });
	}

	TEST_CASE_METHOD(RealmListFixture, "A cut off list of workers ends the connection of the realm", "[realm_workers]")
	{
		CHECK(Tell({ MakeWorker("a", 5, 100) }, 1) == PacketParseResult::Disconnect);
		CHECK(GetRealmList() == Addresses{ { "database.example", 1000 } });
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// How a realm learns from the login server which accounts were deleted.

#include "mock_database.h"
#include "recording_connection.h"

#include "auth_protocol/account_deletion.h"
#include "base/timer_queue.h"
#include "binary_io/memory_source.h"
#include "login_server/realm.h"
#include "login_server/realm_manager.h"

#include "asio/io_service.hpp"

namespace mmo
{
	namespace
	{
		struct AccountDeletionFixture
		{
			asio::io_service ioService;
			TimerQueue timerQueue{ ioService };
			RealmManager realmManager{ 16 };
			MockDatabase accounts;
			HeldDatabase database;
			std::shared_ptr<RecordingConnection> connection = std::make_shared<RecordingConnection>();
			std::shared_ptr<Realm> realm = std::make_shared<Realm>(realmManager, database.async, connection, "127.0.0.1", timerQueue);

			AccountDeletionFixture()
			{
				realmManager.AddRealm(realm);
			}

			void LogIn()
			{
				realm->SetAuthenticatedForTest(1);
			}

			PacketParseResult Ask(const auth::AccountDeletionPosition& last)
			{
				std::string body;
				io::StringSink sink{ body };
				io::Writer writer{ sink };
				writer << last;

				const std::string framed = framePacket(auth::realm_login_packet::AccountDeletionsRequest, body);
				io::MemorySource source{ framed.data(), framed.data() + framed.size() };
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == ReceiveState::Complete);
				return connection->listener->connectionPacketReceived(packet);
			}

			auth::AccountDeletionBatch GetAnswer()
			{
				database.Complete(accounts);
				// The answer of the database has to come back over the strand.
				CHECK_FALSE(connection->WroteAnything());
				connection->RunStrand();
				REQUIRE(connection->flushed.size() == 1);

				const std::string& sent = connection->flushed.front();
				io::MemorySource source{ sent.data(), sent.data() + sent.size() };
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == ReceiveState::Complete);
				CHECK(packet.GetId() == auth::login_realm_packet::AccountDeletions);

				auth::AccountDeletionBatch batch;
				REQUIRE(packet >> batch);
				return batch;
			}
		};
	}

	TEST_CASE_METHOD(AccountDeletionFixture, "A realm gets the deleted accounts after the last one it finished", "[account_deletion][admin]")
	{
		LogIn();
		accounts.knownDeletion = { 4, 44 };
		accounts.accountDeletions = { { { 5, 0xFFFFFFFFFFFFFFFF }, 100 }, { { 7, 77 }, 200 } };

		REQUIRE(Ask({ 4, 44 }) == PacketParseResult::Pass);
		const auth::AccountDeletionBatch answer = GetAnswer();
		CHECK(answer.after == auth::AccountDeletionPosition{ 4, 44 });
		CHECK(answer.isKnown);
		CHECK(answer.entries == accounts.accountDeletions);
	}

	TEST_CASE_METHOD(AccountDeletionFixture, "A realm learns that the list does not contain its last entry", "[account_deletion][admin]")
	{
		LogIn();
		accounts.knownDeletion = { 4, 44 };
		accounts.accountDeletions = { { { 5, 55 }, 100 } };

		REQUIRE(Ask({ 4, 45 }) == PacketParseResult::Pass);
		const auth::AccountDeletionBatch answer = GetAnswer();
		CHECK_FALSE(answer.isKnown);
		CHECK(answer.entries.empty());
	}

	TEST_CASE_METHOD(AccountDeletionFixture, "Only a realm that is logged in gets the deleted accounts", "[account_deletion][admin]")
	{
		CHECK(Ask({}) == PacketParseResult::Disconnect);

		realmManager.NotifyAccountDeletionsAvailable();
		connection->RunStrand();
		CHECK_FALSE(connection->WroteAnything());

		LogIn();
		realmManager.NotifyAccountDeletionsAvailable();
		CHECK_FALSE(connection->WroteAnything());
		connection->RunStrand();
		CHECK(connection->flushed.size() == 1);
	}
}

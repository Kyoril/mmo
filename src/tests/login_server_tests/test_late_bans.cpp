// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.


// A ban that arrives while a session is being verified must not be overtaken by the answer. The realm would let the player
// in after the kick, and nobody would kick it again.

#include "mock_database.h"
#include "recording_connection.h"

#include "base/timer_queue.h"
#include "binary_io/memory_source.h"
#include "login_server/realm.h"
#include "login_server/realm_manager.h"

#include "asio/io_service.hpp"

namespace mmo
{
	namespace
	{
		constexpr uint64 Account = 7;

		struct VerificationFixture
		{
			asio::io_service ioService;
			TimerQueue timerQueue{ ioService };
			RealmManager realmManager{ 16 };
			HeldDatabase database;
			MockDatabase data;
			std::shared_ptr<RecordingConnection> connection = std::make_shared<RecordingConnection>();
			std::shared_ptr<Realm> realm = std::make_shared<Realm>(realmManager, database.async, connection, "127.0.0.1", timerQueue);

			VerificationFixture()
			{
				realmManager.AddRealm(realm);
				realm->SetAuthenticatedForTest(1);
				data.accountAuthData.emplace();
				data.accountAuthData->id = Account;
				data.accountAuthData->sessionKey = "0123456789ABCDEF";
				data.accountAuthData->banned = BanState::None;
			}

			void AskForSession()
			{
				HashGeneratorSha1 hash;
				hash.update("ANNA", 4);
				hash.update(uint32{ 22 });
				hash.update(uint32{ 11 });
				Sha1_Add_BigNumbers(hash, { BigNumber(data.accountAuthData->sessionKey) });
				const SHA1Hash proof = hash.finalize();

				std::string body;
				io::StringSink sink{ body };
				io::Writer writer{ sink };
				writer << io::write<uint64>(1) << io::write_dynamic_range<uint8>(std::string("ANNA")) << io::write<uint32>(11) << io::write<uint32>(22)
					<< io::write_range(proof);
				const std::string framed = framePacket(auth::realm_login_packet::ClientAuthSession, body);
				io::MemorySource source{ framed.data(), framed.data() + framed.size() };
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == ReceiveState::Complete);
				REQUIRE(connection->listener->connectionPacketReceived(packet) == PacketParseResult::Pass);
			}

			void Kick(const uint64 account, const auth::SessionKickReason reason)
			{
				realmManager.NotifyAccountKicked(account, reason);
				connection->RunStrand();
			}

			/// Lets the database answer with what it read before.
			auth::AuthResult FinishVerification()
			{
				connection->flushed.clear();
				database.Complete(data);
				connection->RunStrand();
				REQUIRE(connection->flushed.size() == 1);
				const std::string& sent = connection->flushed.front();
				io::MemorySource source{ sent.data(), sent.data() + sent.size() };
				auth::IncomingPacket packet;
				REQUIRE(auth::IncomingPacket::Start(packet, source) == ReceiveState::Complete);
				REQUIRE(packet.GetId() == auth::login_realm_packet::ClientAuthSessionResponse);
				uint64 request = 0;
				uint8 result = 0;
				REQUIRE(packet >> io::read<uint64>(request) >> io::read<uint8>(result));
				return static_cast<auth::AuthResult>(result);
			}
		};
	}

	TEST_CASE_METHOD(VerificationFixture, "A session is refused if its account is banned or deleted while it is verified", "[late_bans]")
	{
		const auth::SessionKickReason reason = GENERATE(auth::session_kick_reason::AccountBanned, auth::session_kick_reason::AccountDeleted);
		AskForSession();
		Kick(Account, reason);
		CHECK(FinishVerification() == auth::auth_result::FailNoAccess);

		// The next one reads for itself whether the account is still banned.
		AskForSession();
		CHECK(FinishVerification() == auth::auth_result::Success);
	}

	TEST_CASE_METHOD(VerificationFixture, "Other kicks do not refuse a session that is verified", "[late_bans]")
	{
		AskForSession();
		Kick(Account + 1, auth::session_kick_reason::AccountBanned);
		// Comes from the very login that is verified here.
		Kick(Account, auth::session_kick_reason::LoggedInElsewhere);
		CHECK(FinishVerification() == auth::auth_result::Success);
	}
}

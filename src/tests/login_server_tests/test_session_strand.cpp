// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// The login server runs two io threads, and its database result dispatcher is a bare
// ioService.post() -- so a completion lands on whichever thread is free, which is not
// necessarily the one that owns the session the completion belongs to.
//
// That matters because every one of these completions ends in a packet. sendSinglePacket
// builds the packet straight into the connection's send buffer and records byte offsets into
// it (the packet's own size field is patched in at Finish()), while the connection's send
// completion runs on the strand and does `m_sending.swap(m_sendBuffer); m_sendBuffer.clear()`.
// Run those two concurrently and the buffer is swapped away under a half-written packet:
// Finish() then patches a size into a buffer that no longer holds the packet, which is the
// `(position + size) <= m_buffer.size()` assert in StringSink::Overwrite that took the login
// server down mid-realm-list. In a release build there is no assert, just a memcpy past the
// end of a std::string.
//
// So the invariant these tests hold: a session's database results run on that session's
// strand, never inline on whatever thread completed the request.

#include "catch.hpp"

#include "login_server/player.h"
#include "login_server/player_manager.h"
#include "login_server/realm.h"
#include "login_server/realm_manager.h"
#include "auth_protocol/auth_connection.h"
#include "binary_io/memory_source.h"
#include "binary_io/string_sink.h"
#include "binary_io/writer.h"
#include "base/timer_queue.h"
#include "mock_database.h"
#include "recording_connection.h"

// For game::ProtocolVersion only -- a challenge that misreports it never reaches the database.
#include "game_protocol/game_protocol.h"

#include "asio/io_service.hpp"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace mmo
{
	namespace
	{
		/// The version and protocol prologue both the client's and the realm's challenge open with.
		std::string challengePrologue()
		{
			std::string body;
			io::StringSink sink{ body };
			io::Writer writer{ sink };
			writer
				<< io::write<uint8>(1)
				<< io::write<uint8>(0)
				<< io::write<uint8>(0)
				<< io::write<uint16>(1)
				<< io::write<uint32>(auth::ProtocolVersion)
				<< io::write<uint32>(game::ProtocolVersion);

			return body;
		}
	}

	// The path that actually crashed: a client's account lookup completes off-strand and the
	// session answers it with a packet. Before the fix that packet was built on the completing
	// thread, straight into a send buffer the strand is free to swap away at any moment.
	TEST_CASE("PlayerDatabaseResultsRunOnTheConnectionStrand", "[session_strand]")
	{
		auto connection = std::make_shared<RecordingConnection>();

		PlayerManager playerManager{ 16 };
		RealmManager realmManager{ 16 };
		MockDatabase mockDatabase;
		HeldDatabase database;

		auto player = std::make_shared<Player>(playerManager, realmManager, database.async,
			connection, "127.0.0.1");
		playerManager.AddPlayer(player);

		// A logon challenge, which is what makes the session ask the database for the account.
		std::string body = challengePrologue();
		{
			io::StringSink sink{ body };
			io::Writer writer{ sink };
			writer
				<< io::write<uint32>(0x656e5553)	// 'enUS'
				<< io::write_dynamic_range<uint8>(std::string("TESTACCOUNT"));
		}

		const std::string framed = framePacket(auth::client_login_packet::LogonChallenge, body);
		io::MemorySource source{ framed.data(), framed.data() + framed.size() };
		auth::IncomingPacket challenge;
		REQUIRE(auth::IncomingPacket::Start(challenge, source) == ReceiveState::Complete);

		REQUIRE(connection->listener != nullptr);
		REQUIRE(connection->listener->connectionPacketReceived(challenge) == PacketParseResult::Pass);

		// The challenge itself answers nothing -- the session is waiting on the database.
		REQUIRE_FALSE(connection->WroteAnything());

		// The account is unknown, so the completion takes the rejection path. Which answer it
		// sends does not matter here; that it sends one from this thread is the whole point.
		mockDatabase.accountData = std::nullopt;
		database.Complete(mockDatabase);

		// Nothing may have touched the connection yet.
		CHECK(connection->sendBuffer.empty());
		CHECK(connection->flushed.empty());
		REQUIRE(connection->postedToStrand.size() == 1);

		// ...and the answer still goes out, once the strand gets to it.
		connection->RunStrand();
		CHECK(connection->flushed.size() == 1);
	}

	// The realm link carries the same hazard and is exercised far harder: the login server runs
	// one account lookup per player entering a realm, all of it on a single long-lived connection
	// that is simultaneously carrying pings.
	TEST_CASE("RealmDatabaseResultsRunOnTheConnectionStrand", "[session_strand]")
	{
		asio::io_service ioService;
		TimerQueue timerQueue{ ioService };

		auto connection = std::make_shared<RecordingConnection>();

		RealmManager realmManager{ 16 };
		MockDatabase mockDatabase;
		HeldDatabase database;

		auto realm = std::make_shared<Realm>(realmManager, database.async, connection,
			"127.0.0.1", timerQueue);

		std::string body = challengePrologue();
		{
			io::StringSink sink{ body };
			io::Writer writer{ sink };
			writer << io::write_dynamic_range<uint8>(std::string("TESTREALM"));
		}

		const std::string framed = framePacket(auth::realm_login_packet::LogonChallenge, body);
		io::MemorySource source{ framed.data(), framed.data() + framed.size() };
		auth::IncomingPacket challenge;
		REQUIRE(auth::IncomingPacket::Start(challenge, source) == ReceiveState::Complete);

		REQUIRE(connection->listener != nullptr);
		REQUIRE(connection->listener->connectionPacketReceived(challenge) == PacketParseResult::Pass);

		REQUIRE_FALSE(connection->WroteAnything());

		// An unknown realm name, so the completion answers with a rejection.
		mockDatabase.realmAuthData = std::nullopt;
		database.Complete(mockDatabase);

		CHECK(connection->sendBuffer.empty());
		CHECK(connection->flushed.empty());
		REQUIRE(connection->postedToStrand.size() == 1);

		connection->RunStrand();
		CHECK(connection->flushed.size() == 1);
	}
}

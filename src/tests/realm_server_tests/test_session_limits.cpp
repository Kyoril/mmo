// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "sessions/session_limits.h"

#include "catch.hpp"

#include <memory>

using namespace mmo;

namespace
{
	constexpr GameTime Start = 100'000;

	struct FakeConnection
	{
		void Abort() { ++aborted; }
		int aborted = 0;
	};
}

TEST_CASE("Entering a crowded place does not reach the limits of the realm", "[session_limits]")
{
	ClientRequestLimiter limiter(Start);

	// Names, items and creatures of 200 players at once, over and over
	for (GameTime now = Start; now < Start + 60'000; now += 10'000)
	{
		for (int i = 0; i < 2'000; ++i)
		{
			REQUIRE(limiter.Check(game::client_realm_packet::NameQuery, now) == PacketVerdict::Accept);
		}
	}
}

TEST_CASE("A client that floods the realm is disconnected", "[session_limits]")
{
	ClientRequestLimiter limiter(Start);
	int accepted = 0;
	while (limiter.Check(game::client_realm_packet::NameQuery, Start) == PacketVerdict::Accept)
	{
		REQUIRE(++accepted < 10'000);
	}
	CHECK(limiter.Check(game::client_realm_packet::NameQuery, Start) == PacketVerdict::Disconnect);
}

TEST_CASE("Requests to the database and chat are ignored beyond their limit", "[session_limits]")
{
	const uint16 packetId = GENERATE(as<uint16>{}, game::client_realm_packet::CharEnum, game::client_realm_packet::MailListRequest, game::client_realm_packet::ChatMessage);
	ClientRequestLimiter limiter(Start);

	int accepted = 0;
	for (int i = 0; i < 1'000; ++i)
	{
		const PacketVerdict verdict = limiter.Check(packetId, Start);
		REQUIRE(verdict != PacketVerdict::Disconnect);
		accepted += verdict == PacketVerdict::Accept ? 1 : 0;
	}
	CHECK(accepted >= 20);
	CHECK(accepted <= 100);

	// It works again right after
	CHECK(limiter.Check(packetId, Start + 1'000) == PacketVerdict::Accept);
}

TEST_CASE("A notice is repeated at most once per interval", "[session_limits]")
{
	NoticeInterval notice(2'000);
	CHECK(notice.IsDue(Start));
	CHECK_FALSE(notice.IsDue(Start));
	CHECK_FALSE(notice.IsDue(Start + 1'999));

	// What was held back does not count: whoever keeps trying still reads it every two seconds.
	CHECK(notice.IsDue(Start + 2'000));
	CHECK_FALSE(notice.IsDue(Start + 3'999));
	CHECK(notice.IsDue(Start + 4'000));
}

TEST_CASE("A closed connection that does not go away is cut", "[session_limits]")
{
	ClosingConnections<FakeConnection> closing;
	const auto stuck = std::make_shared<FakeConnection>();
	auto gone = std::make_shared<FakeConnection>();
	closing.Add(stuck, Start);
	closing.Add(gone, Start);

	gone.reset();
	closing.Sweep(Start + 1'000);
	CHECK(stuck->aborted == 0);
	CHECK(closing.GetCount() == 1);

	closing.Sweep(Start + ClosingConnections<FakeConnection>::TimeoutMs);
	CHECK(stuck->aborted == 1);
	CHECK(closing.GetCount() == 0);
}

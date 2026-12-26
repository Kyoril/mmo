// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/channel_sessions.h"

using namespace mmo;

namespace
{
	using Members = std::unordered_set<uint64>;

	ChannelEntry Entry(const uint32 channel, const uint32 room)
	{
		return { channel, room, 0, "Channel" };
	}

	void Enter(ChannelSessions& sessions, const uint64 character, const uint64 session, const std::vector<ChannelEntry>& channels)
	{
		sessions.Begin(character, session);
		sessions.Enter(character, channels);
	}
}

TEST_CASE("Members are listed per room", "[channels]")
{
	ChannelSessions sessions;
	Enter(sessions, 10, 1, { Entry(1, 0), Entry(2, 0) });
	Enter(sessions, 11, 1, { Entry(1, 1) });
	Enter(sessions, 12, 1, { Entry(1, 0) });

	CHECK(sessions.GetMembers(1, 0) == Members{ 10, 12 });
	CHECK(sessions.GetMembers(1, 1) == Members{ 11 });
	CHECK(sessions.GetMembers(2, 0) == Members{ 10 });
	CHECK(sessions.GetMembers(3, 0).empty());
}

TEST_CASE("Entering again replaces the rooms of the character", "[channels]")
{
	ChannelSessions sessions;
	Enter(sessions, 10, 1, { Entry(1, 0), Entry(2, 0) });
	Enter(sessions, 10, 1, { Entry(1, 3) });

	CHECK(sessions.GetMembers(1, 0).empty());
	CHECK(sessions.GetMembers(1, 3) == Members{ 10 });
	CHECK(sessions.GetMembers(2, 0).empty());

	sessions.Join(10, Entry(1, 4));
	CHECK(sessions.GetMembers(1, 3).empty());
	CHECK(sessions.GetMembers(1, 4) == Members{ 10 });
}

TEST_CASE("A removed character is in no room", "[channels]")
{
	ChannelSessions sessions;
	Enter(sessions, 10, 1, { Entry(1, 0), Entry(2, 0) });
	Enter(sessions, 11, 1, { Entry(1, 0) });
	sessions.Remove(10, 1);
	sessions.Remove(10, 1);

	CHECK(sessions.GetMembers(1, 0) == Members{ 11 });
	CHECK(sessions.GetMembers(2, 0).empty());
}

TEST_CASE("Leaving a channel keeps the others", "[channels]")
{
	ChannelSessions sessions;
	Enter(sessions, 10, 1, { Entry(1, 0), Entry(2, 0) });
	sessions.Leave(10, 1);
	sessions.Leave(10, 1);
	sessions.Leave(99, 1);

	CHECK(sessions.GetMembers(1, 0).empty());
	CHECK(sessions.GetMembers(2, 0) == Members{ 10 });
}

TEST_CASE("An older session that ends keeps the rooms of the newer one", "[channels]")
{
	ChannelSessions sessions;
	Enter(sessions, 10, 1, { Entry(1, 0) });
	Enter(sessions, 10, 2, { Entry(1, 0) });
	sessions.Remove(10, 1);
	CHECK(sessions.GetMembers(1, 0) == Members{ 10 });

	sessions.Remove(10, 2);
	CHECK(sessions.GetMembers(1, 0).empty());
	sessions.Join(10, Entry(1, 0));
	CHECK(sessions.GetMembers(1, 0).empty());
}

TEST_CASE("A session begins to play a character only once", "[channels]")
{
	ChannelSessions sessions;
	CHECK(sessions.Begin(10, 1));
	CHECK_FALSE(sessions.Begin(10, 1));
	sessions.Enter(10, { Entry(1, 0) });
	CHECK_FALSE(sessions.Begin(10, 1));
	CHECK(sessions.GetMembers(1, 0) == Members{ 10 });

	// Another login does.
	CHECK(sessions.Begin(10, 2));
	CHECK(sessions.GetMembers(1, 0).empty());
	sessions.Remove(10, 2);
	CHECK(sessions.Begin(10, 2));
}

TEST_CASE("Channels of a character that left meanwhile are ignored", "[channels]")
{
	ChannelSessions sessions;
	sessions.Begin(10, 1);
	sessions.Remove(10, 1);
	sessions.Enter(10, { Entry(1, 0) });
	CHECK(sessions.GetMembers(1, 0).empty());
}

TEST_CASE("The channels of a character are known", "[channel_sessions]")
{
	ChannelSessions sessions;
	CHECK(sessions.GetChannels(10).empty());
	sessions.Begin(10, 1);
	sessions.Enter(10, { { 1, 4 }, { 2, 0 } });

	const std::vector<ChannelRoom> channels = sessions.GetChannels(10);
	REQUIRE(channels.size() == 2);
	CHECK(channels[0].channel == 1);
	CHECK(channels[0].room == 4);
	CHECK(channels[1].channel == 2);
}

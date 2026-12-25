// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/world_entry.h"

using namespace mmo;

namespace
{
	using Phase = WorldEntry::Phase;
	using Left = WorldEntry::LeftAction;

	constexpr uint64 Ticket = 77;

	WorldEntry In(const Phase phase, const uint64 ticketId = Ticket)
	{
		WorldEntry entry;
		if (phase >= Phase::Joining)
		{
			entry.BeginJoin(ticketId);
		}
		if (phase >= Phase::Prepared && ticketId != 0)
		{
			REQUIRE(entry.OnPrepared());
		}
		if (phase >= Phase::InWorld)
		{
			REQUIRE(entry.OnJoined());
		}
		REQUIRE(entry.GetPhase() == phase);
		return entry;
	}
}

TEST_CASE("What it means that a node gave a character back", "[world_entry]")
{
	struct Row
	{
		Phase phase;
		auth::WorldLeftReason reason;
		Left expected;
		Left expectedDuringLogout;
	};

	using namespace auth::world_left_reason;
	const Row rows[] = {
		{ Phase::InWorld, Logout, Left::FinishLogout, Left::FinishLogout },
		{ Phase::InWorld, Teleport, Left::ChangeMap, Left::FinishLogout },
		{ Phase::InWorld, auth::world_left_reason::ConnectionLost, Left::ReturnConnectionLost, Left::FinishLogout },
		{ Phase::InWorld, Disconnect, Left::EndSession, Left::EndSession },
		{ Phase::Prepared, Logout, Left::FinishLogout, Left::FinishLogout },
		{ Phase::Prepared, auth::world_left_reason::ConnectionLost, Left::ReturnUnreachable, Left::FinishLogout },
		{ Phase::Prepared, Disconnect, Left::EndSession, Left::EndSession },
		{ Phase::Joining, Logout, Left::FinishLogout, Left::FinishLogout },
		{ Phase::Joining, Disconnect, Left::EndSession, Left::EndSession },
	};

	for (const Row& row : rows)
	{
		CAPTURE(static_cast<int>(row.phase), static_cast<int>(row.reason));
		WorldEntry entry = In(row.phase);
		CHECK(entry.OnLeft(row.reason) == row.expected);
		CHECK(entry.GetPhase() == Phase::Outside);
		CHECK_FALSE(entry.IsDirect());

		WorldEntry leaving = In(row.phase);
		CHECK(leaving.OnLogoutRequested() == WorldEntry::LogoutAction::OrderLeave);
		CHECK(leaving.OnLeft(row.reason) == row.expectedDuringLogout);
	}

	// A report that comes late must not touch what the player does now.
	CHECK(In(Phase::Outside).OnLeft(Disconnect) == Left::Ignore);
}

TEST_CASE("A logout asks the node only if it has the character", "[world_entry]")
{
	CHECK(In(Phase::Outside).OnLogoutRequested() == WorldEntry::LogoutAction::Finish);

	for (const Phase phase : { Phase::Joining, Phase::Prepared, Phase::InWorld })
	{
		WorldEntry entry = In(phase);
		CHECK(entry.OnLogoutRequested() == WorldEntry::LogoutAction::OrderLeave);
		CHECK(entry.OnLogoutRequested() == WorldEntry::LogoutAction::Wait);
	}
}

TEST_CASE("The answers of the node do not undo a logout", "[world_entry]")
{
	WorldEntry entry = In(Phase::Joining);
	entry.OnLogoutRequested();

	SECTION("it takes the character")
	{
		CHECK_FALSE(entry.OnPrepared());
		CHECK_FALSE(entry.OnJoined());
		CHECK(entry.OnLeft(auth::world_left_reason::Logout) == Left::FinishLogout);
	}

	SECTION("it refuses the character, and will not report it as left")
	{
		CHECK(entry.OnJoinFailed() == WorldEntry::FailureAction::FinishLogout);
	}
}

TEST_CASE("A refused character is sent elsewhere unless its client is loading", "[world_entry]")
{
	WorldEntry joining = In(Phase::Joining);
	CHECK(joining.OnJoinFailed() == WorldEntry::FailureAction::TryElsewhere);
	CHECK(joining.GetPhase() == Phase::Outside);

	CHECK(In(Phase::Prepared).OnJoinFailed() == WorldEntry::FailureAction::ReturnToSelection);
}

TEST_CASE("A client can only report the connection it was given", "[world_entry]")
{
	CHECK(In(Phase::Prepared).OnClientLostNode(Ticket));
	CHECK(In(Phase::InWorld).OnClientLostNode(Ticket));

	CHECK_FALSE(In(Phase::InWorld).OnClientLostNode(Ticket + 1));
	CHECK_FALSE(In(Phase::Joining).OnClientLostNode(Ticket));
	CHECK_FALSE(In(Phase::Outside).OnClientLostNode(0));
	CHECK_FALSE(In(Phase::InWorld, 0).OnClientLostNode(0));

	// Reported twice, or while logging out: the order is on its way already.
	WorldEntry entry = In(Phase::InWorld);
	CHECK(entry.OnClientLostNode(Ticket));
	CHECK_FALSE(entry.OnClientLostNode(Ticket));
	CHECK(entry.OnLogoutRequested() == WorldEntry::LogoutAction::Wait);
	CHECK(entry.OnLeft(auth::world_left_reason::ConnectionLost) == Left::FinishLogout);
}

TEST_CASE("A map change goes on although the client reported the old connection", "[world_entry]")
{
	// The node had already sent the character on its way when the realm heard of the lost connection.
	WorldEntry entry = In(Phase::InWorld);
	CHECK(entry.OnClientLostNode(Ticket));
	CHECK(entry.OnLeft(auth::world_left_reason::Teleport) == Left::ChangeMap);
}

TEST_CASE("Without a ticket the realm forwards", "[world_entry]")
{
	CHECK(In(Phase::InWorld).IsDirect());
	CHECK_FALSE(In(Phase::InWorld, 0).IsDirect());

	// The node reports the character as in the world without preparing it first.
	WorldEntry entry = In(Phase::Joining, 0);
	CHECK(entry.OnJoined());
	CHECK(entry.GetPhase() == Phase::InWorld);
}

TEST_CASE("A character that changes the shard goes on to the next node", "[world_entry]")
{
	SECTION("from the world")
	{
		WorldEntry entry = In(Phase::InWorld);
		CHECK(entry.OnLeft(auth::world_left_reason::ShardChange) == Left::ChangeShard);
	}
	SECTION("although its client lost the old node already")
	{
		WorldEntry entry = In(Phase::InWorld);
		REQUIRE(entry.OnClientLostNode(Ticket));
		CHECK(entry.OnLeft(auth::world_left_reason::ShardChange) == Left::ChangeShard);
	}
	SECTION("unless the player logs out")
	{
		WorldEntry entry = In(Phase::InWorld);
		REQUIRE(entry.OnLogoutRequested() == WorldEntry::LogoutAction::OrderLeave);
		CHECK(entry.OnLeft(auth::world_left_reason::ShardChange) == Left::FinishLogout);
	}
	SECTION("or is gone already")
	{
		WorldEntry entry;
		CHECK(entry.OnLeft(auth::world_left_reason::ShardChange) == Left::Ignore);
	}
}

TEST_CASE("A change of the shard that fails at the end leads to the loading screen", "[world_entry]")
{
	WorldEntry entry;
	entry.BeginShardChange(Ticket);
	REQUIRE(entry.GetPhase() == Phase::Joining);
	REQUIRE(entry.IsDirect());

	SECTION("because the node refuses")
	{
		CHECK(entry.OnJoinFailed() == WorldEntry::FailureAction::ShowLoadingScreen);
	}
	SECTION("because the client got lost before it was there")
	{
		CHECK(entry.OnLeft(auth::world_left_reason::ConnectionLost) == Left::ShowLoadingScreen);
	}
	SECTION("but not for somebody who logs out")
	{
		REQUIRE(entry.OnLogoutRequested() == WorldEntry::LogoutAction::OrderLeave);
		CHECK(entry.OnJoinFailed() == WorldEntry::FailureAction::FinishLogout);
	}
	SECTION("and not once the character is there")
	{
		REQUIRE(entry.OnJoined());
		CHECK(entry.OnLeft(auth::world_left_reason::ConnectionLost) == Left::ReturnConnectionLost);
	}
	SECTION("and not for the next entry")
	{
		entry.OnJoinFailed();
		entry.BeginJoin(Ticket);
		CHECK(entry.OnJoinFailed() == WorldEntry::FailureAction::TryElsewhere);
	}
}

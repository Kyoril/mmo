// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/shard_change.h"
#include "realm_server/services/placement/shard_directory.h"

#include "base/clock.h"

using namespace mmo;

namespace
{
	using Phase = ShardChange::Phase;
	using Action = ShardChange::Action;
	using namespace auth::reservation_status;

	constexpr uint64 Ticket = 77;
	constexpr uint64 OtherTicket = 78;
	constexpr NodeId Node = 2;
	constexpr GameTime Now = 1000;

	const InstanceId Target = GenerateInstanceId();

	/// Brings a change to a phase the way it gets there in the game.
	ShardChange In(const Phase phase)
	{
		ShardChange change;
		if (phase >= Phase::Reserving)
		{
			change.Begin(Target, Node, Ticket, Now);
		}
		if (phase >= Phase::ClientConnecting)
		{
			REQUIRE(change.OnReservation(Ticket, Reserved) == Action::SendPrepareNode);
		}
		if (phase >= Phase::HandingOver)
		{
			REQUIRE(change.OnReservation(Ticket, ClientWaiting) == Action::OrderHandOver);
		}
		if (phase == Phase::Cancelling)
		{
			REQUIRE(change.Cancel() == Action::RecallHandOver);
		}
		if (phase == Phase::Adopting)
		{
			REQUIRE(change.OnCharacterReleased() == Action::Adopt);
		}
		REQUIRE(change.GetPhase() == phase);
		return change;
	}
}

TEST_CASE("A change of the shard goes from the reservation to the arrival", "[shard_change]")
{
	ShardChange change = In(Phase::Adopting);
	CHECK(change.GetTarget() == Target);
	CHECK(change.GetNode() == Node);
	CHECK(change.GetTicketId() == Ticket);
	change.OnArrived();
	CHECK(change.GetPhase() == Phase::None);
}

TEST_CASE("A refused or lost reservation ends the change as long as the character has not gone", "[shard_change]")
{
	const auto phase = GENERATE(Phase::Reserving, Phase::ClientConnecting);
	const auto status = GENERATE(Refused, Lost);
	ShardChange change = In(phase);
	CHECK(change.OnReservation(Ticket, status) == Action::Fail);
	CHECK(change.GetPhase() == Phase::None);
	CHECK(change.OnReservation(Ticket, status) == Action::Nothing);
}

TEST_CASE("If the client no longer waits, the old node is asked to keep the character", "[shard_change]")
{
	ShardChange change = In(Phase::HandingOver);
	REQUIRE(change.OnReservation(Ticket, Lost) == Action::RecallHandOver);
	REQUIRE(change.GetPhase() == Phase::Cancelling);

	SECTION("it does")
	{
		CHECK(change.OnHandOverGivenUp(Ticket) == Action::Fail);
		CHECK(change.GetPhase() == Phase::None);
	}
	SECTION("it is too late")
	{
		CHECK(change.OnCharacterReleased() == Action::Adopt);
		CHECK(change.OnAdoptionFailed() == Action::ShowLoadingScreen);
		CHECK(change.GetPhase() == Phase::None);
	}
}

TEST_CASE("A character that could not go in time starts over", "[shard_change]")
{
	ShardChange change = In(Phase::HandingOver);
	CHECK(change.OnHandOverGivenUp(Ticket) == Action::StartOver);
	CHECK(change.GetPhase() == Phase::None);
}

TEST_CASE("Taking a change back", "[shard_change]")
{
	SECTION("before the hand over is at once")
	{
		ShardChange change = In(GENERATE(Phase::Reserving, Phase::ClientConnecting));
		CHECK(change.Cancel() == Action::DropReservation);
		CHECK(change.GetPhase() == Phase::None);
	}
	SECTION("during the hand over waits for the old node")
	{
		ShardChange change = In(Phase::Cancelling);
		CHECK(change.Cancel() == Action::Nothing);

		SECTION("which kept the character")
		{
			CHECK(change.OnHandOverGivenUp(Ticket) == Action::DropReservation);
			CHECK(change.GetPhase() == Phase::None);
		}
		SECTION("which has let it go already")
		{
			CHECK(change.OnCharacterReleased() == Action::Adopt);
			CHECK(change.GetPhase() == Phase::Adopting);
		}
		SECTION("and the client does not matter any more")
		{
			CHECK(change.OnReservation(Ticket, Lost) == Action::Nothing);
			CHECK(change.OnHandOverGivenUp(Ticket) == Action::DropReservation);
		}
	}
	SECTION("wins over a client that got lost before")
	{
		ShardChange change = In(Phase::HandingOver);
		REQUIRE(change.OnReservation(Ticket, Lost) == Action::RecallHandOver);
		CHECK(change.Cancel() == Action::Nothing);
		CHECK(change.OnHandOverGivenUp(Ticket) == Action::DropReservation);
	}
	SECTION("comes too late once the character has gone")
	{
		ShardChange change = In(Phase::Adopting);
		CHECK(change.Cancel() == Action::Nothing);
		CHECK(change.GetPhase() == Phase::Adopting);
	}
	SECTION("does nothing without a change")
	{
		ShardChange change;
		CHECK(change.Cancel() == Action::Nothing);
	}
}

TEST_CASE("A target node that does not take the character leads to the loading screen", "[shard_change]")
{
	ShardChange change = In(Phase::Adopting);
	CHECK(change.OnReservation(Ticket, Lost) == Action::Nothing);
	CHECK(change.OnAdoptionFailed() == Action::ShowLoadingScreen);
	CHECK(change.GetPhase() == Phase::None);
}

TEST_CASE("A character given away without a hand over gets the loading screen", "[shard_change]")
{
	ShardChange change = In(GENERATE(Phase::None, Phase::Reserving, Phase::ClientConnecting));
	CHECK(change.OnCharacterReleased() == Action::ShowLoadingScreen);
	CHECK(change.GetPhase() == Phase::None);
}

TEST_CASE("Answers to an earlier change are ignored", "[shard_change]")
{
	const auto phase = GENERATE(Phase::Reserving, Phase::ClientConnecting, Phase::HandingOver, Phase::Cancelling, Phase::Adopting);
	ShardChange change = In(phase);
	for (const auto status : { Reserved, Refused, ClientWaiting, Lost })
	{
		CHECK(change.OnReservation(OtherTicket, status) == Action::Nothing);
	}
	CHECK(change.OnHandOverGivenUp(OtherTicket) == Action::Nothing);
	CHECK(change.GetPhase() == phase);
}

TEST_CASE("Repeated answers do not repeat a step", "[shard_change]")
{
	ShardChange change = In(Phase::HandingOver);
	CHECK(change.OnReservation(Ticket, Reserved) == Action::Nothing);
	CHECK(change.OnReservation(Ticket, ClientWaiting) == Action::Nothing);
	CHECK(change.GetPhase() == Phase::HandingOver);
}

TEST_CASE("The old node stops trying before the reservation ends", "[shard_change]")
{
	const ShardChange change = In(Phase::HandingOver);
	CHECK(change.GetHandOverTime(Now) == 28 * constants::OneSecond);
	CHECK(change.GetHandOverTime(Now + 5 * constants::OneSecond) == 23 * constants::OneSecond);
	CHECK(change.GetHandOverTime(Now + 29 * constants::OneSecond) == 0);
	CHECK(change.GetHandOverTime(Now + 60 * constants::OneSecond) == 0);
}

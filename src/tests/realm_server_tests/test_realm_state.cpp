// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game/shutdown_countdown.h"
#include "realm_server/services/operations/operations_messages.h"
#include "realm_server/sessions/realm_state.h"

using namespace mmo;

namespace
{
	struct RealmStateFixture
	{
		GameTime systemTime = 22 * constants::OneHour;
		GameTime now = 5000;
		RealmState state{ [this]() { return systemTime; }, [this]() { return now; } };

		void Wait(const GameTime time)
		{
			systemTime = (systemTime + time) % constants::OneDay;
			now += time;
		}
	};
}

TEST_CASE_METHOD(RealmStateFixture, "A worker's time of day does not depend on its clock", "[realm_state]")
{
	CHECK(state.GetTimeOfDay() == 22 * constants::OneHour);

	// The service is on a machine whose clock is hours away.
	RealmStateKnown known;
	known.timeOfDay = 9 * constants::OneHour;
	known.systemTimeOfDay = 8 * constants::OneHour;
	known.offset = constants::OneHour;
	state.Fill(known);
	CHECK(state.GetTimeOfDay() == 9 * constants::OneHour);
	Wait(3 * constants::OneHour);
	CHECK(state.GetTimeOfDay() == 12 * constants::OneHour);

	state.SetTimeOfDay(23 * constants::OneHour);
	Wait(2 * constants::OneHour);
	CHECK(state.GetTimeOfDay() == constants::OneHour);
}

TEST_CASE_METHOD(RealmStateFixture, "Whoever comes later sees the time that is left", "[realm_state]")
{
	CHECK_FALSE(state.GetShutdownSeconds());

	SECTION("Known from the start")
	{
		RealmStateKnown known;
		known.shutdown = ShutdownState::Pending;
		known.remainingSeconds = 60;
		state.Fill(known);
	}

	SECTION("Announced")
	{
		state.SetShutdown(60);
	}

	CHECK(state.GetShutdownSeconds() == 60);
	Wait(10 * constants::OneSecond + 1);
	CHECK(state.GetShutdownSeconds() == 50);
	Wait(50 * constants::OneSecond);
	CHECK_FALSE(state.GetShutdownSeconds());
}

TEST_CASE_METHOD(RealmStateFixture, "Nobody hears of a shutdown that was cancelled", "[realm_state]")
{
	state.SetShutdown(60);
	state.SetShutdown(ShutdownCountdownCancelled);
	CHECK_FALSE(state.GetShutdownSeconds());

	state.SetShutdown(60);
	state.Fill(RealmStateKnown());
	CHECK_FALSE(state.GetShutdownSeconds());
}

TEST_CASE_METHOD(RealmStateFixture, "A worker knows which of the realm's features are off", "[realm_state]")
{
	const auto isAvailable = [this](const game::Subsystem subsystem) { return state.GetSubsystems().IsAvailable(subsystem, nullptr); };
	CHECK(isAvailable(game::subsystem::Guild));

	RealmStateKnown known;
	known.motd = "Hello";
	known.switches = { { game::subsystem::Guild, 0 }, { game::subsystem::Pets, 1 } };
	state.Fill(known);
	CHECK(state.GetMotd() == "Hello");
	CHECK_FALSE(isAvailable(game::subsystem::Guild));

	// What the nodes own is up to them.
	CHECK_FALSE(isAvailable(game::subsystem::Pets));

	CHECK(state.SwitchSubsystem(game::subsystem::Guild, true));
	CHECK_FALSE(state.SwitchSubsystem(game::subsystem::Guild, true));
	CHECK(isAvailable(game::subsystem::Guild));
}

TEST_CASE_METHOD(RealmStateFixture, "A worker learns the name of the realm", "[realm_state]")
{
	CHECK(state.GetName().empty());
	RealmStateKnown known;
	known.name = "Haven";
	state.Fill(known);
	CHECK(state.GetName() == "Haven");
}

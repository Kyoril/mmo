// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A login needs the services from the first step to the last. If they are away for a few seconds, every player who
// comes in that time would be thrown out without this wait; if they stay away, nobody may wait for ever.

#include "catch.hpp"
#include "linked_bus_fixture.h"

#include "realm_server/sessions/hub_wait.h"

#include <optional>

using namespace mmo;

namespace
{
	struct WaitFixture : LinkedBusFixture
	{
		std::optional<HubWait> wait{ std::in_place, first.bus, [this]() { return first.now; } };

		/// What the waiting ones were told, in order.
		std::vector<std::pair<int, bool>> told;

		void Ask(const int number)
		{
			wait->WhenReachable([this, number](const bool isReachable) { told.emplace_back(number, isReachable); });
		}

		void Pass(const GameTime time)
		{
			first.now += time;
			wait->Update();
		}
	};

	using Told = std::vector<std::pair<int, bool>>;
}

TEST_CASE_METHOD(WaitFixture, "Nobody waits while the services are there", "[hub_wait]")
{
	Ask(1);
	CHECK(told == Told{ { 1, true } });

	Pass(HubWait::Limit);
	CHECK(told.size() == 1);
}

TEST_CASE_METHOD(WaitFixture, "Logins go on in their order when the services return", "[hub_wait]")
{
	firstToHub.isConnected = false;
	Ask(1);
	Pass(constants::OneSecond);
	Ask(2);
	Pass(constants::OneSecond);
	CHECK(told.empty());

	firstToHub.isConnected = true;
	// Whoever comes in the same moment does not overtake them.
	Ask(3);
	CHECK(told.empty());
	Pass(constants::OneSecond);
	CHECK(told == Told{ { 1, true }, { 2, true }, { 3, true } });

	Pass(HubWait::Limit);
	CHECK(told.size() == 3);
}

TEST_CASE_METHOD(WaitFixture, "Logins go on when the services of the next hub open", "[hub_wait]")
{
	first.bus.RemoveHubRoute();
	Ask(1);
	first.bus.SetHubRoute(firstToHub);
	Ask(2);
	Pass(constants::OneSecond);
	CHECK(told.empty());
	first.bus.SetServicesOpen(true);
	Pass(constants::OneSecond);
	CHECK(told == Told{ { 1, true }, { 2, true } });
}

TEST_CASE_METHOD(WaitFixture, "A login does not wait for ever", "[hub_wait]")
{
	firstToHub.isConnected = false;
	Ask(1);
	Pass(constants::OneSecond);
	Ask(2);
	Pass(HubWait::Limit - constants::OneSecond - 1);
	CHECK(told.empty());
	Pass(1);
	CHECK(told == Told{ { 1, false } });
	Pass(constants::OneSecond);
	CHECK(told == Told{ { 1, false }, { 2, false } });
}

TEST_CASE_METHOD(WaitFixture, "Whoever is called may ask again", "[hub_wait]")
{
	firstToHub.isConnected = false;
	const bool isBack = GENERATE(true, false);
	wait->WhenReachable([this](const bool isReachable)
	{
		told.emplace_back(1, isReachable);
		Ask(2);
	});
	Ask(3);

	firstToHub.isConnected = isBack;
	Pass(isBack ? constants::OneSecond : HubWait::Limit);
	// The second has its own time to wait if they are still away.
	CHECK(told == (isBack ? Told{ { 1, true }, { 2, true }, { 3, true } } : Told{ { 1, false }, { 3, false } }));
	Pass(HubWait::Limit);
	CHECK(told.size() == 3);
}

TEST_CASE_METHOD(WaitFixture, "Nobody is called after the end", "[hub_wait]")
{
	firstToHub.isConnected = false;
	Ask(1);

	firstToHub.isConnected = true;
	wait.reset();
	CHECK(told.empty());
}

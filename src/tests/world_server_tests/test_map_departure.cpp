// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// An answer that moves a character which no longer wants to go, or moves it twice, takes a player out of a world they
// are playing in.

#include "catch.hpp"

#include "world_server/map_departure.h"

using namespace mmo;

namespace
{
	MapDeparture::Target To(const uint32 map, const float x = 1.0f)
	{
		MapDeparture::Target target;
		target.map = map;
		target.position = Vector3(x, 2.0f, 3.0f);
		target.facing = Radian(1.5f);
		target.landsSafely = true;
		return target;
	}
}

TEST_CASE("A character goes once the realm has a place", "[map_departure]")
{
	MapDeparture departure;
	uint32 departures = 0;
	MapDeparture::Target target = To(7);
	target.onDeparture = [&departures]() { ++departures; };

	const auto number = departure.Ask(target);
	REQUIRE(number);
	CHECK(departure.IsAsking());

	const auto go = departure.OnAnswer(*number, true);
	REQUIRE(go);
	CHECK(go->map == 7);
	CHECK(go->position == target.position);
	CHECK(go->facing == target.facing);
	CHECK(go->landsSafely);
	CHECK(departures == 0);
	REQUIRE(go->onDeparture);
	go->onDeparture();
	CHECK(departures == 1);

	CHECK_FALSE(departure.IsAsking());
	CHECK_FALSE(departure.OnAnswer(*number, true));
}

TEST_CASE("The realm is asked once per map", "[map_departure]")
{
	MapDeparture departure;
	const auto first = departure.Ask(To(7, 1.0f));
	REQUIRE(first);
	CHECK_FALSE(departure.Ask(To(7, 5.0f)));

	SECTION("and answers the first question")
	{
		const auto go = departure.OnAnswer(*first, true);
		REQUIRE(go);
		CHECK(go->position.x == 1.0f);
	}
	SECTION("another map is another question")
	{
		const auto second = departure.Ask(To(8));
		REQUIRE(second);
		CHECK(*second != *first);

		CHECK_FALSE(departure.OnAnswer(*first, true));
		CHECK_FALSE(departure.OnAnswer(*first, false));
		const auto go = departure.OnAnswer(*second, true);
		REQUIRE(go);
		CHECK(go->map == 8);
	}
}

TEST_CASE("A refused character stays and may ask again", "[map_departure]")
{
	MapDeparture departure;
	const auto first = departure.Ask(To(7));
	REQUIRE(first);
	CHECK_FALSE(departure.OnAnswer(*first, false));
	CHECK_FALSE(departure.IsAsking());

	const auto second = departure.Ask(To(7));
	REQUIRE(second);
	CHECK(departure.OnAnswer(*second, true));
}

TEST_CASE("A late answer moves nobody", "[map_departure]")
{
	MapDeparture departure;
	const auto first = departure.Ask(To(7));
	REQUIRE(first);
	departure.Cancel();
	CHECK_FALSE(departure.IsAsking());

	SECTION("who stays")
	{
		CHECK_FALSE(departure.OnAnswer(*first, true));
	}
	SECTION("who asked again")
	{
		const auto second = departure.Ask(To(7));
		REQUIRE(second);
		CHECK_FALSE(departure.OnAnswer(*first, true));
		CHECK(departure.IsAsking());
	}
}

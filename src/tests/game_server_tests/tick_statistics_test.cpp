// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_server/world/tick_statistics.h"

using namespace mmo;
using namespace std::chrono_literals;

namespace
{
	const TickStatistics::Clock::time_point Start{ 5h };
}

TEST_CASE("Tick figures are reported once a minute", "[tick_statistics]")
{
	TickStatistics statistics;

	CHECK_FALSE(statistics.Add(Start, Start + 10ms));
	CHECK_FALSE(statistics.Add(Start + 20s, Start + 20s + 30ms));
	CHECK_FALSE(statistics.Add(Start + 40s, Start + 40s + 31ms));

	const auto summary = statistics.Add(Start + 60s, Start + 60s + 49ms);
	REQUIRE(summary);
	CHECK(summary->ticks == 4);
	CHECK(summary->averageMs == Approx(30.0));
	CHECK(summary->longestMs == Approx(49.0));

	// 31 and 49 ms: a tick of exactly 30 ms still fits into the interval.
	CHECK(summary->slowTicks == 2);
}

TEST_CASE("Tick figures start over after a report", "[tick_statistics]")
{
	TickStatistics statistics;
	statistics.Add(Start, Start + 500ms);
	REQUIRE(statistics.Add(Start + 61s, Start + 61s + 500ms));

	CHECK_FALSE(statistics.Add(Start + 62s, Start + 62s + 2ms));
	CHECK_FALSE(statistics.Add(Start + 121s, Start + 121s + 2ms));

	const auto summary = statistics.Add(Start + 122s, Start + 122s + 2ms);
	REQUIRE(summary);
	CHECK(summary->ticks == 3);
	CHECK(summary->longestMs == Approx(2.0));
	CHECK(summary->slowTicks == 0);
}

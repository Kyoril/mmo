// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Breath runs down under water and refills in the air. The server keeps it in a BreathTracker that only
// settles on transitions and predicts when the next thing happens in between.

#include "game_server/objects/breath_tracker.h"

#include "catch.hpp"

using namespace mmo;

namespace
{
	constexpr GameTime start = 1'000'000;

	void Configure(BreathTracker& tracker)
	{
		BreathSettings settings;
		settings.durationSeconds = 30.0f;
		settings.refillSeconds = 10.0f;
		settings.drownIntervalMs = 2000;
		tracker.Configure(start, settings);
	}
}

TEST_CASE("Breath runs down under water and refills in the air", "[breath]")
{
	BreathTracker tracker;
	Configure(tracker);
	CHECK(tracker.GetRate(start) == 0.0f);
	CHECK(tracker.GetNextEventTime(start) == 0);

	tracker.SetSubmerged(start, true);
	CHECK(tracker.GetRate(start) == -1.0f);
	CHECK(tracker.GetCurrent(start + 12'000) == Approx(18.0f));
	CHECK(tracker.GetNextEventTime(start) == start + 30'000);

	// 12 of 30 seconds are missing, which are 4 of the 10 seconds a full refill takes.
	tracker.SetSubmerged(start + 12'000, false);
	CHECK(tracker.GetRate(start + 12'000) == Approx(3.0f));
	CHECK(tracker.GetNextEventTime(start + 12'000) == start + 16'000);
	CHECK(tracker.GetCurrent(start + 20'000) == Approx(30.0f));
	CHECK(tracker.GetRate(start + 20'000) == 0.0f);
}

TEST_CASE("Drowning hits every interval once breath is empty", "[breath]")
{
	BreathTracker tracker;
	Configure(tracker);
	tracker.SetSubmerged(start, true);

	CHECK(tracker.ConsumeDrowningHits(start + 30'000) == 0);
	CHECK(tracker.GetNextEventTime(start + 30'000) == start + 32'000);
	CHECK(tracker.ConsumeDrowningHits(start + 31'999) == 0);
	CHECK(tracker.ConsumeDrowningHits(start + 32'000) == 1);
	CHECK(tracker.ConsumeDrowningHits(start + 32'000) == 0);
	CHECK(tracker.ConsumeDrowningHits(start + 34'000) == 1);

	SECTION("Surfacing ends it")
	{
		tracker.SetSubmerged(start + 35'000, false);
		CHECK(tracker.ConsumeDrowningHits(start + 60'000) == 0);
	}

	SECTION("Switching breath off ends it, and it is full afterwards")
	{
		tracker.SetDisabled(start + 35'000, true);
		CHECK(tracker.ConsumeDrowningHits(start + 60'000) == 0);
		CHECK(tracker.GetNextEventTime(start + 60'000) == 0);

		tracker.SetDisabled(start + 60'000, false);
		CHECK(tracker.GetCurrent(start + 60'000) == Approx(30.0f));
		CHECK(tracker.GetNextEventTime(start + 60'000) == start + 90'000);
	}

	SECTION("A quick breath of air is only worth a little")
	{
		tracker.SetSubmerged(start + 35'000, false);
		tracker.SetSubmerged(start + 36'000, true);
		CHECK(tracker.GetCurrent(start + 36'000) == Approx(3.0f));
		CHECK(tracker.ConsumeDrowningHits(start + 40'999) == 0);
		CHECK(tracker.ConsumeDrowningHits(start + 41'000) == 1);
	}
}

TEST_CASE("An empty breath always leads to a hit, however often it was settled", "[breath]")
{
	// Every settle rounds, so the breath can be empty slightly before the calculated time
	for (GameTime step = 1; step < 400; ++step)
	{
		BreathTracker tracker;
		Configure(tracker);
		tracker.SetSubmerged(start, true);

		GameTime now = start;
		while (now < start + 31'000)
		{
			now += step;
			(void)tracker.ConsumeDrowningHits(now);
		}

		REQUIRE(tracker.GetCurrent(now) == 0.0f);
		REQUIRE(tracker.GetNextEventTime(now) != 0);
	}
}

TEST_CASE("A changed maximum keeps the filled share", "[breath]")
{
	BreathTracker tracker;
	Configure(tracker);
	tracker.SetMaxPercent(start, 100.0f);
	CHECK(tracker.GetMax() == Approx(60.0f));

	tracker.SetSubmerged(start, true);
	tracker.SetMaxPercent(start + 45'000, 0.0f);
	CHECK(tracker.GetMax() == Approx(30.0f));
	CHECK(tracker.GetCurrent(start + 45'000) == Approx(7.5f));
	CHECK(tracker.ConsumeDrowningHits(start + 45'000) == 0);

	tracker.SetMaxPercent(start + 45'000, -500.0f);
	CHECK(tracker.GetMax() == Approx(3.0f));
}

TEST_CASE("Swimming at the surface is not under water", "[breath]")
{
	const BreathSettings settings;
	CHECK_FALSE(IsUnderWater(-1.0f, false, settings));
	CHECK_FALSE(IsUnderWater(1.5f, false, settings));
	CHECK_FALSE(IsUnderWater(1.9f, false, settings));
	CHECK(IsUnderWater(2.1f, false, settings));
	CHECK(IsUnderWater(1.9f, true, settings));
	CHECK_FALSE(IsUnderWater(1.5f, true, settings));
}

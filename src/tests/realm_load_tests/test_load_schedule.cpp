// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_load/load_schedule.h"

#include <algorithm>

using namespace mmo;

namespace
{
	/// Nobody does anything except the given action.
	LoadProfile Only(const LoadAction action, const GameTime interval)
	{
		LoadProfile profile;
		profile.intervals.fill(0);
		profile[action] = interval;
		return profile;
	}
}

TEST_CASE("1000 clients spread their saves over the minute", "[load_schedule]")
{
	LoadSchedule schedule(Only(LoadAction::Save, 60000), 1000, 1);
	for (uint32 client = 0; client < 1000; ++client)
	{
		schedule.Start(client, 0);
	}

	size_t total = 0;
	for (GameTime second = 1; second <= 60; ++second)
	{
		const size_t saves = schedule.TakeDue(second * 1000).size();
		CHECK(saves >= 5);
		CHECK(saves <= 35);
		total += saves;
	}
	CHECK(total == 1000);
}

TEST_CASE("A late caller gets every action once and keeps the rhythm", "[load_schedule]")
{
	LoadSchedule schedule(Only(LoadAction::Whisper, 1000), 1, 7);
	schedule.Start(0, 0);

	const auto first = schedule.TakeDue(1000);
	REQUIRE(first.size() == 1);
	const GameTime time = first[0].time;
	CHECK(first[0].action == LoadAction::Whisper);

	// More than three intervals late.
	const auto late = schedule.TakeDue(time + 3500);
	REQUIRE(late.size() == 1);
	CHECK(late[0].time == time + 1000);

	CHECK(schedule.TakeDue(time + 3999).empty());
	const auto next = schedule.TakeDue(time + 4000);
	REQUIRE(next.size() == 1);
	CHECK(next[0].time == time + 4000);
}

TEST_CASE("A stopped client has nothing due", "[load_schedule]")
{
	LoadSchedule schedule(Only(LoadAction::Save, 1000), 2, 3);
	schedule.Start(0, 0);
	schedule.Start(1, 0);
	schedule.Stop(0);

	const auto due = schedule.TakeDue(1000);
	REQUIRE(due.size() == 1);
	CHECK(due[0].client == 1);

	// Starting twice does not double its actions.
	schedule.Start(0, 1000);
	schedule.Start(0, 1000);
	const auto again = schedule.TakeDue(2000);
	CHECK(std::count_if(again.begin(), again.end(), [](const LoadSchedule::Due& entry) { return entry.client == 0; }) == 1);
}

TEST_CASE("Zero switches an action off", "[load_schedule]")
{
	LoadProfile profile;
	profile[LoadAction::Relog] = 0;
	LoadSchedule schedule(profile, 1, 5);
	schedule.Start(0, 0);

	size_t others = 0;
	for (GameTime minute = 1; minute <= 120; ++minute)
	{
		for (const LoadSchedule::Due& due : schedule.TakeDue(minute * 60000))
		{
			CHECK(due.action != LoadAction::Relog);
			++others;
		}
	}
	CHECK(others > 0);
}

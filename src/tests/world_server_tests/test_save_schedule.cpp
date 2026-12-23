// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "world_server/save_schedule.h"

#include <array>

using namespace mmo;

TEST_CASE("The first saves are spread over the interval", "[save_schedule]")
{
	constexpr GameTime interval = 60000;
	constexpr GameTime now = 500000;

	// Characters who enter together, with successive guids: no quarter of the minute gets much more than its share.
	std::array<uint32, 4> quarters{};
	for (uint64 guid = 1; guid <= 200; ++guid)
	{
		const GameTime first = GetFirstSaveTime(guid, now, interval);
		REQUIRE(first > now);
		REQUIRE(first <= now + interval);
		CHECK(first == GetFirstSaveTime(guid, now, interval));
		++quarters[(first - now - 1) / (interval / 4)];
	}
	for (const uint32 count : quarters)
	{
		CHECK(count >= 40);
		CHECK(count <= 60);
	}
}

TEST_CASE("Only a change is worth a save", "[save_schedule]")
{
	SaveFilter filter;
	CHECK(filter.IsChanged("level 1"));
	CHECK_FALSE(filter.IsChanged("level 1"));
	CHECK(filter.IsChanged("level 2"));
	CHECK_FALSE(filter.IsChanged("level 2"));

	// Back to an earlier state is a change as well.
	CHECK(filter.IsChanged("level 1"));
}

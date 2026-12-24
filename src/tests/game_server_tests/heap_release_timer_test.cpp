// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "game_server/world/heap_release_timer.h"

using namespace mmo;

namespace
{
	constexpr GameTime Now = 1000000;
}

TEST_CASE("Memory is only released after something was freed", "[heap_release]")
{
	HeapReleaseTimer timer;

	CHECK_FALSE(timer.IsDue(Now));
	CHECK_FALSE(timer.IsDue(Now + 3600000));
}

TEST_CASE("Memory is released once, ten seconds after it was freed", "[heap_release]")
{
	HeapReleaseTimer timer;
	timer.OnMemoryFreed(Now);

	CHECK_FALSE(timer.IsDue(Now));
	CHECK_FALSE(timer.IsDue(Now + 9999));
	CHECK(timer.IsDue(Now + 10000));
	CHECK_FALSE(timer.IsDue(Now + 10001));
	CHECK_FALSE(timer.IsDue(Now + 3600000));
}

TEST_CASE("Several instances that close together are one release", "[heap_release]")
{
	HeapReleaseTimer timer;
	timer.OnMemoryFreed(Now);
	timer.OnMemoryFreed(Now + 4000);
	timer.OnMemoryFreed(Now + 9000);

	CHECK(timer.IsDue(Now + 10000));
	CHECK_FALSE(timer.IsDue(Now + 19000));
}

TEST_CASE("Instances that close all the time do not put the release off", "[heap_release]")
{
	HeapReleaseTimer timer;

	int releases = 0;
	for (GameTime time = Now; time <= Now + 60000; time += 1000)
	{
		if ((time - Now) % 3000 == 0)
		{
			timer.OnMemoryFreed(time);
		}
		releases += timer.IsDue(time) ? 1 : 0;
	}
	CHECK(releases >= 5);
}

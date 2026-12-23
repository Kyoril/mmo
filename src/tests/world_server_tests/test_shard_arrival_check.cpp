// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "world_server/shard_arrival_check.h"

#include <limits>

using namespace mmo;

TEST_CASE("A character may walk on while it changes shards", "[shard_arrival]")
{
	const Vector3 start(100.0f, 20.0f, -50.0f);
	const float speed = 7.0f;

	CHECK(IsArrivalPlausible(start, start, speed, 0, false));
	CHECK(IsArrivalPlausible(start, start + Vector3(3.5f, 0.0f, 0.0f), speed, 200, false));

	// 7 * 1.35 * 1.2 s + 0.5 = 11.84 m
	CHECK(IsArrivalPlausible(start, start + Vector3(0.0f, 0.0f, 11.8f), speed, 200, false));
	CHECK_FALSE(IsArrivalPlausible(start, start + Vector3(0.0f, 0.0f, 11.9f), speed, 200, false));
	CHECK_FALSE(IsArrivalPlausible(start, start + Vector3(9.0f, 0.0f, 9.0f), speed, 200, false));
	CHECK(IsArrivalPlausible(start, start + Vector3(0.0f, 0.0f, 20.0f), speed, 1200, false));
}

TEST_CASE("Height counts like distance, except for a fall", "[shard_arrival]")
{
	const Vector3 start(100.0f, 200.0f, -50.0f);
	CHECK(IsArrivalPlausible(start, start + Vector3(2.0f, 3.0f, 0.0f), 7.0f, 200, false));
	CHECK_FALSE(IsArrivalPlausible(start, start + Vector3(0.0f, 30.0f, 0.0f), 7.0f, 200, false));
	CHECK_FALSE(IsArrivalPlausible(start, start + Vector3(0.0f, 30.0f, 0.0f), 7.0f, 200, true));
	CHECK_FALSE(IsArrivalPlausible(start, start - Vector3(0.0f, 30.0f, 0.0f), 7.0f, 200, false));
	CHECK(IsArrivalPlausible(start, start - Vector3(0.0f, 30.0f, 0.0f), 7.0f, 200, true));
	CHECK_FALSE(IsArrivalPlausible(start, start - Vector3(30.0f, 30.0f, 0.0f), 7.0f, 200, true));
}

TEST_CASE("Numbers that are none are not plausible", "[shard_arrival]")
{
	const float nan = std::numeric_limits<float>::quiet_NaN();
	CHECK_FALSE(IsArrivalPlausible(Vector3(0.0f, 0.0f, 0.0f), Vector3(nan, 0.0f, 0.0f), 7.0f, 0, false));
	CHECK_FALSE(IsArrivalPlausible(Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, nan, 0.0f), 7.0f, 0, true));
}

TEST_CASE("Reporting the arrival late does not carry a character any further", "[shard_arrival]")
{
	const Vector3 start(100.0f, 20.0f, -50.0f);
	const float speed = 7.0f;

	// 7 * 1.35 * 3 s + 0.5 = 28.85 m
	CHECK(IsArrivalPlausible(start, start + Vector3(28.8f, 0.0f, 0.0f), speed, 2000, false));
	CHECK(IsArrivalPlausible(start, start + Vector3(28.8f, 0.0f, 0.0f), speed, 60000, false));
	CHECK_FALSE(IsArrivalPlausible(start, start + Vector3(28.9f, 0.0f, 0.0f), speed, 60000, false));
	CHECK_FALSE(IsArrivalPlausible(start, start + Vector3(0.0f, 28.9f, 0.0f), speed, 60000, false));
}

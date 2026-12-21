// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "mmo_client/net/login_queue_state.h"

using namespace mmo;

TEST_CASE("A place that is ready before the character screen is back is not lost", "[login_queue]")
{
	LoginQueueState queue;
	queue.OnEnterWorld(7);
	CHECK(queue.OnStatus(1));
	CHECK(queue.OnPlaceReady());

	// Only now is there a screen which asks.
	CHECK(queue.GetPosition() == 1);
	CHECK(queue.IsPlaceReady());
	CHECK(queue.TakePlace() == 7);

	// Taken once: the next character list must not enter the world again.
	CHECK(queue.GetPosition() == 0);
	CHECK_FALSE(queue.IsPlaceReady());
}

TEST_CASE("Nothing is left of the login queue after leaving it", "[login_queue]")
{
	LoginQueueState queue;
	queue.OnEnterWorld(7);
	REQUIRE(queue.OnStatus(5));

	queue.Clear();
	CHECK(queue.GetPosition() == 0);

	// These were on their way already.
	CHECK_FALSE(queue.OnStatus(4));
	CHECK_FALSE(queue.OnPlaceReady());
	CHECK(queue.GetPosition() == 0);
}

TEST_CASE("Who comes too late for a place and waits again has no place", "[login_queue]")
{
	LoginQueueState queue;
	queue.OnEnterWorld(7);
	REQUIRE(queue.OnStatus(1));
	REQUIRE(queue.OnPlaceReady());
	queue.OnEnterWorld(7);
	REQUIRE(queue.OnStatus(9));

	CHECK(queue.GetPosition() == 9);
	CHECK_FALSE(queue.IsPlaceReady());
}

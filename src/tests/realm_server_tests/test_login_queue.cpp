// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/placement/login_queue.h"

using namespace mmo;

namespace
{
	typedef std::vector<std::pair<uint64, uint32>> Positions;
}

TEST_CASE("The queue serves in the order of arrival", "[login_queue]")
{
	LoginQueue queue;
	CHECK_FALSE(queue.Front(0).has_value());
	CHECK(queue.Join(11, 0) == 1);
	CHECK(queue.Join(12, 0) == 2);
	CHECK(queue.Join(13, 0) == 3);
	CHECK(queue.Front(0) == uint64(11));
	CHECK(queue.GetLength(0) == 3);

	CHECK(queue.Leave(11));
	CHECK(queue.Front(0) == uint64(12));
	CHECK(queue.GetPosition(11) == 0);
	CHECK(queue.GetPosition(13) == 2);
	CHECK_FALSE(queue.Leave(11));
}

TEST_CASE("Only those behind move up", "[login_queue]")
{
	LoginQueue queue;
	queue.Join(11, 0);
	queue.Join(12, 0);
	queue.Join(13, 0);
	CHECK(queue.TakeChangedPositions().empty());

	queue.Leave(12);
	CHECK(queue.TakeChangedPositions() == Positions{ { 13, 2 } });
	CHECK(queue.TakeChangedPositions().empty());
}

TEST_CASE("Maps have separate queues", "[login_queue]")
{
	LoginQueue queue;
	queue.Join(11, 0);
	CHECK(queue.Join(12, 5) == 1);
	CHECK(queue.GetMaps() == std::vector<MapId>{ 0, 5 });
	queue.Leave(11);
	CHECK(queue.GetMaps() == std::vector<MapId>{ 5 });
	CHECK(queue.GetPosition(12) == 1);
}

TEST_CASE("Joining again keeps the position, joining elsewhere gives it up", "[login_queue]")
{
	LoginQueue queue;
	queue.Join(11, 0);
	queue.Join(12, 0);
	CHECK(queue.Join(11, 0) == 1);
	CHECK(queue.GetLength(0) == 2);

	CHECK(queue.Join(11, 5) == 1);
	CHECK(queue.GetPosition(12) == 1);
	CHECK(queue.GetLength(0) == 1);
}

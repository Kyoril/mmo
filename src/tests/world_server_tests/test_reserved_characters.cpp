// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "world_server/reserved_characters.h"

using namespace mmo;

namespace
{
	NodeTicket Ticket(const uint64 id)
	{
		NodeTicket ticket;
		ticket.id = id;
		return ticket;
	}
}

TEST_CASE("A reservation is found by its ticket until it expires", "[reserved_characters]")
{
	ReservedCharacters reserved;
	const auto hold = std::make_shared<int>(1);
	CHECK_FALSE(reserved.Add(7, Ticket(100), InstanceId(), hold, 1000, 1));
	CHECK(hold.use_count() == 2);

	REQUIRE(reserved.FindByTicket(100, 1000));
	CHECK(reserved.FindByTicket(100, 1000)->characterGuid == 7);
	CHECK(reserved.FindByTicket(100, 30999));
	CHECK_FALSE(reserved.FindByTicket(100, 31000));
	CHECK_FALSE(reserved.FindByTicket(101, 1000));

	CHECK(reserved.TakeExpired(30999).empty());
	const auto expired = reserved.TakeExpired(31000);
	REQUIRE(expired.size() == 1);
	CHECK(expired[0].characterGuid == 7);
	CHECK(expired[0].ticket.id == 100);
	CHECK(reserved.TakeExpired(31000).empty());
}

TEST_CASE("A character has one reservation at most", "[reserved_characters]")
{
	ReservedCharacters reserved;
	reserved.Add(7, Ticket(100), InstanceId(), nullptr, 0, 1);
	const auto replaced = reserved.Add(7, Ticket(101), InstanceId(), nullptr, 0, 1);
	REQUIRE(replaced);
	CHECK(replaced->ticket.id == 100);
	CHECK_FALSE(reserved.FindByTicket(100, 0));
	CHECK(reserved.FindByTicket(101, 0));
}

TEST_CASE("Only the right ticket ends a reservation, and the instance is free then", "[reserved_characters]")
{
	ReservedCharacters reserved;
	const auto hold = std::make_shared<int>(1);
	reserved.Add(7, Ticket(100), InstanceId(), hold, 0, 1);
	CHECK_FALSE(reserved.Take(7, 99));
	CHECK_FALSE(reserved.Take(8, 100));
	CHECK(hold.use_count() == 2);
	CHECK(reserved.Take(7, 100));
	CHECK(hold.use_count() == 1);
	CHECK_FALSE(reserved.Take(7, 100));
}

TEST_CASE("The reservations of a lost worker end, those of others stay", "[reserved_characters]")
{
	ReservedCharacters reserved;
	NodeTicket first;
	first.id = 11;
	NodeTicket second;
	second.id = 22;
	reserved.Add(1, first, InstanceId{}, nullptr, 0, 1);
	reserved.Add(2, second, InstanceId{}, nullptr, 0, 2);

	const auto taken = reserved.TakeOf(1);
	REQUIRE(taken.size() == 1);
	CHECK(taken[0].characterGuid == 1);
	CHECK(taken[0].ticket.id == 11);
	CHECK_FALSE(reserved.FindByTicket(11, 0));
	REQUIRE(reserved.FindByTicket(22, 0));
	CHECK(reserved.FindByTicket(22, 0)->worker == 2);
}

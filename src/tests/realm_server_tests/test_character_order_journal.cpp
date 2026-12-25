// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/character_order_journal.h"

using namespace mmo;

namespace
{
	using Order = CharacterOrderJournal::Order;

	std::vector<uint16> OpCodes(const std::vector<Order>& orders)
	{
		std::vector<uint16> opCodes;
		for (const Order& order : orders)
		{
			opCodes.push_back(order.opCode);
		}
		return opCodes;
	}
}

TEST_CASE("The next node gets exactly the orders the previous one did not see", "[character_order_journal]")
{
	CharacterOrderJournal journal;
	journal.Record(1, 10, { 'x' });
	journal.Begin(1);
	journal.Record(1, 11, { 'a' });
	journal.Record(2, 12, {});
	journal.Record(1, 13, { 'b', 'c' });
	journal.Record(1, 11, { 'd' });

	SECTION("in their order")
	{
		const std::vector<Order> orders = journal.Take(1, 1);
		CHECK(OpCodes(orders) == std::vector<uint16>{ 13, 11 });
		CHECK(orders[0].payload == std::vector<char>{ 'b', 'c' });
		CHECK(orders[1].payload == std::vector<char>{ 'd' });
	}
	SECTION("none if it saw them all")
	{
		CHECK(journal.Take(1, 3).empty());
	}
	SECTION("none if it claims to have seen more than there were")
	{
		CHECK(journal.Take(1, 4).empty());
	}
	SECTION("only once")
	{
		CHECK(journal.Take(1, 0).size() == 3);
		journal.Record(1, 14, {});
		CHECK(journal.Take(1, 0).empty());
	}
	SECTION("none after the hand over was given up")
	{
		journal.End(1);
		CHECK(journal.Take(1, 0).empty());
	}
	SECTION("counted from the latest hand over")
	{
		journal.Begin(1);
		journal.Record(1, 15, {});
		CHECK(OpCodes(journal.Take(1, 0)) == std::vector<uint16>{ 15 });
	}
}

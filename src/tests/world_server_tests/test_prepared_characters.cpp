// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "world_server/packet_budget.h"
#include "world_server/prepared_characters.h"

#include <string>

using namespace mmo;

namespace
{
	NodeTicket MakeTicket(const uint64 id)
	{
		NodeTicket ticket;
		ticket.id = id;
		ticket.key.fill(static_cast<uint8>(id));
		return ticket;
	}
}

TEST_CASE("A ticket is valid for one character, for a while and once", "[prepared_characters]")
{
	PreparedCharacters characters;
	int spawned = 0;
	characters.Add(7, MakeTicket(100), [&spawned]() { ++spawned; }, 5000);

	CHECK(characters.FindByTicket(100, 5000) == 7);
	CHECK(characters.FindByTicket(100, 14999) == 7);
	CHECK_FALSE(characters.FindByTicket(100, 15000));
	CHECK_FALSE(characters.FindByTicket(101, 5000));
	REQUIRE(characters.GetTicketKey(7));
	CHECK(*characters.GetTicketKey(7) == MakeTicket(100).key);
	CHECK(characters.GetTicketKey(8) == nullptr);

	CHECK(characters.Redeem(7));
	CHECK(spawned == 1);
	CHECK_FALSE(characters.FindByTicket(100, 5000));
	CHECK_FALSE(characters.Redeem(7));
	CHECK(spawned == 1);
}

TEST_CASE("Orders wait for the character and keep their order", "[prepared_characters]")
{
	PreparedCharacters characters;
	std::string log;
	characters.Add(7, MakeTicket(1), [&]()
	{
		// The character is in the world from here on.
		log += characters.Contains(7) ? "?" : "S";
	}, 0);

	CHECK(characters.Defer(7, [&log]() { log += "1"; }));
	CHECK(characters.Defer(7, [&log]() { log += "2"; }));
	CHECK_FALSE(characters.Defer(8, [&log]() { log += "x"; }));
	CHECK(log.empty());

	characters.Redeem(7);
	CHECK(log == "S12");
	CHECK_FALSE(characters.Defer(7, []() {}));
}

TEST_CASE("Removing a prepared character leaves nothing behind", "[prepared_characters]")
{
	PreparedCharacters characters;
	std::string log;
	characters.Add(7, MakeTicket(1), [&log]() { log += "S"; }, 0);
	characters.Defer(7, [&log]() { log += "1"; });

	CHECK(characters.Remove(7));
	CHECK_FALSE(characters.Remove(7));
	CHECK_FALSE(characters.Redeem(7));

	// The next visit starts clean.
	characters.Add(7, MakeTicket(2), [&log]() { log += "T"; }, 0);
	CHECK_FALSE(characters.FindByTicket(1, 0));
	characters.Redeem(7);
	CHECK(log == "T");
}

TEST_CASE("Expired characters are listed until they are removed", "[prepared_characters]")
{
	PreparedCharacters characters;
	characters.Add(1, MakeTicket(1), []() {}, 0);
	characters.Add(2, MakeTicket(2), []() {}, 3000);

	CHECK(characters.GetExpired(9999).empty());
	CHECK(characters.GetExpired(10000) == std::vector<uint64>{ 1 });
	CHECK(characters.GetExpired(13000) == std::vector<uint64>{ 1, 2 });
	characters.Remove(1);
	CHECK(characters.GetExpired(13000) == std::vector<uint64>{ 2 });
	CHECK(characters.GetCharacterGuids() == std::vector<uint64>{ 2 });
}

TEST_CASE("The packet budget allows bursts and the average rate", "[packet_budget]")
{
	SECTION("a burst")
	{
		PacketBudget budget(200, 600, 0);
		for (int i = 0; i < 600; ++i)
		{
			REQUIRE(budget.Spend(0));
		}
		CHECK_FALSE(budget.Spend(0));
		CHECK(budget.Spend(5));
		CHECK_FALSE(budget.Spend(5));
	}

	SECTION("a steady stream")
	{
		PacketBudget budget(200, 600, 0);
		for (GameTime now = 0; now < 10000; now += 5)
		{
			REQUIRE(budget.Spend(now));
		}
	}

	SECTION("a pause does not save up more than a burst")
	{
		PacketBudget budget(200, 600, 0);
		int passed = 0;
		while (budget.Spend(1000 * 1000 * 1000))
		{
			++passed;
		}
		CHECK(passed == 600);
	}

	SECTION("a clock that steps back")
	{
		PacketBudget budget(200, 600, 1000);
		CHECK(budget.Spend(500));
	}
}

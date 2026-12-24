// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/groups/group.h"

#include "game/item.h"

using namespace mmo;

namespace
{
	constexpr uint64 Anna = 10;
	constexpr uint64 Bert = 5;
	constexpr uint64 Carl = 7;

	Group MakeGroup()
	{
		Group group{ 1, Anna, "Anna" };
		REQUIRE(group.Add(Bert, "Bert"));
		REQUIRE(group.Add(Carl, "Carl"));
		return group;
	}
}

TEST_CASE("Who founds a group leads it and is a member", "[group_rules]")
{
	const Group group{ 3, Anna, "Anna" };
	CHECK(group.GetId() == 3);
	CHECK(group.GetLeader() == Anna);
	CHECK(group.IsMember(Anna));
	CHECK_FALSE(group.IsMember(Bert));
	CHECK(group.GetLoot() == GroupLoot{ loot_method::GroupLoot, 0, 2 });
}

TEST_CASE("A group has five places, and nobody has two of them", "[group_rules]")
{
	Group group = MakeGroup();
	CHECK_FALSE(group.Add(Bert, "Bert"));
	REQUIRE(group.Add(20, "Dora"));
	CHECK_FALSE(group.IsFull());
	REQUIRE(group.Add(21, "Emil"));
	CHECK(group.IsFull());
	CHECK_FALSE(group.Add(22, "Fritz"));
	CHECK(group.GetMembers().size() == 5);
}

TEST_CASE("The member with the lowest id follows a leader who leaves", "[group_rules]")
{
	Group group = MakeGroup();
	REQUIRE(group.Remove(Anna));
	CHECK(group.GetLeader() == Bert);
	CHECK_FALSE(group.IsMember(Anna));
	CHECK_FALSE(group.Remove(Anna));
	CHECK(group.GetMembers().size() == 2);
}

TEST_CASE("The leader follows a loot master who leaves", "[group_rules]")
{
	Group group = MakeGroup();
	SECTION("a member")
	{
		REQUIRE(group.SetLoot({ loot_method::MasterLoot, Carl, 3 }));
		REQUIRE(group.Remove(Bert));
		CHECK(group.GetLoot().master == Carl);
		REQUIRE(group.Remove(Carl));
		CHECK(group.GetLoot() == GroupLoot{ loot_method::MasterLoot, Anna, 3 });
	}
	SECTION("the leader")
	{
		REQUIRE(group.SetLoot({ loot_method::MasterLoot, Anna, 3 }));
		REQUIRE(group.Remove(Anna));
		CHECK(group.GetLoot().master == Bert);
	}
}

TEST_CASE("Only a member can lead", "[group_rules]")
{
	Group group = MakeGroup();
	CHECK_FALSE(group.SetLeader(99));
	CHECK(group.GetLeader() == Anna);
	CHECK(group.SetLeader(Carl));
	CHECK(group.GetLeader() == Carl);
}

TEST_CASE("Loot rules are checked", "[group_rules]")
{
	Group group = MakeGroup();
	CHECK_FALSE(group.SetLoot({ static_cast<LootMethod>(loot_method::GroupLoot + 1), 0, 2 }));
	CHECK_FALSE(group.SetLoot({ loot_method::RoundRobin, 0, item_quality::Legendary + 1 }));
	CHECK(group.GetLoot() == GroupLoot{});

	CHECK(group.SetLoot({ loot_method::MasterLoot, 0, item_quality::Legendary }));
	CHECK(group.GetLoot().master == Anna);
	CHECK(group.SetLoot({ loot_method::MasterLoot, 99, 2 }));
	CHECK(group.GetLoot().master == Anna);
	CHECK(group.SetLoot({ loot_method::MasterLoot, Bert, 2 }));
	CHECK(group.GetLoot().master == Bert);
	CHECK(group.SetLoot({ loot_method::GroupLoot, Bert, 2 }));
	CHECK(group.GetLoot().master == 0);
}

TEST_CASE("Members are found by their exact name", "[group_rules]")
{
	const Group group = MakeGroup();
	CHECK(group.FindMember("Bert") == Bert);
	CHECK(group.FindMember("bert") == 0);
}

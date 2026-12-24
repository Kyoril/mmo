// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/services/guilds/guild.h"

#include "game/guild_info.h"

using namespace mmo;

namespace
{
	namespace result = game::guild_command_result;

	constexpr uint64 Leader = 1;
	constexpr uint64 Officer = 2;
	constexpr uint64 OtherOfficer = 3;
	constexpr uint64 Veteran = 4;
	constexpr uint64 Initiate = 5;
	constexpr uint64 Stranger = 99;

	Guild MakeGuild()
	{
		return Guild({ 7, "Owls", Leader, "Hello", GetDefaultGuildRanks(), {
			{ Leader, 0, "Lea", 10, 1, 1 },
			{ Officer, 1, "Otto", 9, 1, 1 },
			{ OtherOfficer, 1, "Olga", 9, 1, 1 },
			{ Veteran, 2, "Vera", 8, 1, 1 },
			{ Initiate, 4, "Ina", 1, 1, 1 } } });
	}
}

TEST_CASE("Members of a guild are found by character and by name", "[guild]")
{
	const Guild guild = MakeGuild();
	REQUIRE(guild.FindMember(Veteran));
	CHECK(guild.FindMember(Veteran)->name == "Vera");
	CHECK_FALSE(guild.FindMember(Stranger));

	REQUIRE(guild.FindMember(String("vErA")));
	CHECK(guild.FindMember(String("vErA"))->guid == Veteran);
	CHECK_FALSE(guild.FindMember(String("Ver")));
	CHECK_FALSE(guild.FindMember(String()));
}

TEST_CASE("The rank of a guild member decides what it may do", "[guild]")
{
	Guild guild = MakeGuild();
	CHECK(guild.HasPermission(Leader, guild_rank_permissions::SetMotd));
	CHECK(guild.HasPermission(Officer, guild_rank_permissions::Invite));
	CHECK(guild.HasPermission(Initiate, guild_rank_permissions::WriteGuildChat));
	CHECK_FALSE(guild.HasPermission(Veteran, guild_rank_permissions::Invite));
	CHECK_FALSE(guild.HasPermission(Veteran, guild_rank_permissions::ReadOfficerChat));
	CHECK_FALSE(guild.HasPermission(Stranger, guild_rank_permissions::All));

	// A rank the guild does not have
	guild.SetRank(Leader, 5);
	CHECK_FALSE(guild.HasPermission(Leader, guild_rank_permissions::All));
}

TEST_CASE("Only members of a lower rank can be removed from a guild", "[guild]")
{
	const Guild guild = MakeGuild();
	CHECK(guild.CanRemove(Leader, Officer) == result::Ok);
	CHECK(guild.CanRemove(Officer, Veteran) == result::Ok);
	CHECK(guild.CanRemove(Officer, OtherOfficer) == result::NotAllowed);
	CHECK(guild.CanRemove(Officer, Leader) == result::NotAllowed);
	CHECK(guild.CanRemove(Leader, Leader) == result::NotAllowed);
	CHECK(guild.CanRemove(Veteran, Initiate) == result::NotAllowed);
	CHECK(guild.CanRemove(Officer, Stranger) == result::PlayerNotFound);
	CHECK(guild.CanRemove(Veteran, Stranger) == result::NotAllowed);
}

TEST_CASE("Nobody is raised to the rank of who does it", "[guild]")
{
	Guild guild = MakeGuild();
	CHECK(guild.CanChangeRank(Leader, Initiate, true) == result::Ok);
	CHECK(guild.CanChangeRank(Leader, Veteran, true) == result::Ok);
	CHECK(guild.CanChangeRank(Leader, Officer, true) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Leader, Leader, true) == result::NotAllowed);

	guild.SetRank(Initiate, 3);
	CHECK(guild.CanChangeRank(Officer, Initiate, true) == result::Ok);
	CHECK(guild.CanChangeRank(Officer, Veteran, true) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Officer, Leader, true) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Veteran, Initiate, true) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Officer, Stranger, true) == result::PlayerNotFound);
}

TEST_CASE("Only members of a lower rank can be lowered, down to the last rank", "[guild]")
{
	Guild guild = MakeGuild();
	CHECK(guild.CanChangeRank(Leader, Officer, false) == result::Ok);
	CHECK(guild.CanChangeRank(Officer, Veteran, false) == result::Ok);
	CHECK(guild.CanChangeRank(Officer, OtherOfficer, false) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Officer, Leader, false) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Leader, Leader, false) == result::NotAllowed);
	CHECK(guild.CanChangeRank(Leader, Initiate, false) == result::NotAllowed);
	guild.SetRank(Initiate, 3);
	CHECK(guild.CanChangeRank(Leader, Initiate, false) == result::Ok);
	CHECK(guild.CanChangeRank(Veteran, Initiate, false) == result::NotAllowed);
}

TEST_CASE("A guild changes its members", "[guild]")
{
	Guild guild = MakeGuild();
	guild.Add({ Stranger, guild.GetLowestRank(), "Sven", 3, 1, 1 });
	REQUIRE(guild.FindMember(Stranger));
	CHECK(guild.FindMember(Stranger)->rank == 4);
	guild.SetLevel(Stranger, 6);
	CHECK(guild.FindMember(Stranger)->level == 6);

	guild.Remove(Stranger);
	CHECK_FALSE(guild.FindMember(Stranger));
	CHECK(guild.GetMembers().size() == 5);

	// Harmless for who is no member
	guild.Remove(Stranger);
	guild.SetRank(Stranger, 1);
	guild.SetLevel(Stranger, 1);
	CHECK(guild.GetMembers().size() == 5);
}

TEST_CASE("A guild without ranks allows nothing", "[guild]")
{
	const Guild guild({ 7, "Owls", Leader, "", {}, { { Leader, 0, "Lea", 10, 1, 1 } } });
	CHECK(guild.GetLowestRank() == 0);
	CHECK(guild.CanChangeRank(Leader, Leader, false) == result::NotAllowed);
}

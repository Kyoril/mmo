// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/sessions/follow_links.h"

using namespace mmo;

namespace
{
	constexpr WorkerId Here = 1;
	constexpr WorkerId There = 2;
	constexpr uint64 Gm = 1;
	constexpr uint64 OtherGm = 2;
	constexpr uint64 Anna = 10;
	constexpr uint64 Berta = 20;

	const InstanceId Dungeon = InstanceId::from_string("00000000-0000-0000-0000-000000000001").value();
}

TEST_CASE("A game master follows one character at a time", "[follow_links]")
{
	FollowLinks links;
	CHECK(links.GetFollowed(Gm) == nullptr);
	CHECK_FALSE(links.Follow(Gm, { Anna, There, "Anna" }));
	CHECK(links.SetPlace(Gm, Anna, There, 5, Dungeon));
	REQUIRE(links.GetFollowed(Gm));
	CHECK(links.GetFollowed(Gm)->map == 5);
	CHECK(links.GetFollowed(Gm)->instance == Dungeon);

	// The same one again is no change of the target.
	CHECK_FALSE(links.Follow(Gm, { Anna, There, "Anna" }));

	const auto previous = links.Follow(Gm, { Berta, Here, "Berta" });
	REQUIRE(previous);
	CHECK(previous->character == Anna);
	CHECK(previous->worker == There);

	// What the first one still reports does not matter any more.
	CHECK_FALSE(links.SetPlace(Gm, Anna, There, 6, Dungeon));
	CHECK(links.GetFollowed(Gm)->name == "Berta");
	CHECK(links.GetFollowed(Gm)->instance.is_nil());
	CHECK(links.SetPlace(Gm, Berta, Here, 7, Dungeon));

	const auto stopped = links.Stop(Gm);
	REQUIRE(stopped);
	CHECK(stopped->character == Berta);
	CHECK_FALSE(links.Stop(Gm));
	CHECK_FALSE(links.SetPlace(Gm, Berta, Here, 7, Dungeon));
}

TEST_CASE("Followers on several workers are known until the character leaves", "[follow_links]")
{
	FollowLinks links;
	links.AddFollower(Anna, Gm, Here);
	links.AddFollower(Anna, OtherGm, There);
	links.AddFollower(Berta, Gm, Here);
	CHECK(links.GetFollowers(Anna) == FollowLinks::Followers{ { Gm, Here }, { OtherGm, There } });

	links.RemoveFollower(Anna, Gm, Here);
	links.RemoveFollower(Anna, Gm, Here);
	CHECK(links.TakeFollowers(Anna) == FollowLinks::Followers{ { OtherGm, There } });
	CHECK(links.TakeFollowers(Anna).empty());
	CHECK(links.GetFollowers(Anna).empty());
	CHECK(links.GetFollowers(Berta).size() == 1);
}

TEST_CASE("Two who follow each other are two links", "[follow_links]")
{
	FollowLinks links;
	links.Follow(Gm, { OtherGm, Here, "Other" });
	links.AddFollower(OtherGm, Gm, Here);
	links.Follow(OtherGm, { Gm, Here, "Gm" });
	links.AddFollower(Gm, OtherGm, Here);

	CHECK(links.TakeFollowers(Gm) == FollowLinks::Followers{ { OtherGm, Here } });
	CHECK(links.GetFollowed(Gm));
	CHECK(links.GetFollowers(OtherGm).size() == 1);
}

TEST_CASE("Late news of the worker somebody left do not end a new link", "[follow_links]")
{
	FollowLinks links;

	// Anna logged out there and is followed again, here.
	links.Follow(Gm, { Anna, There, "Anna" });
	CHECK(links.IsFollowing(Gm, Anna, There));
	links.Follow(Gm, { Anna, Here, "Anna" });
	CHECK_FALSE(links.IsFollowing(Gm, Anna, There));
	CHECK_FALSE(links.SetPlace(Gm, Anna, There, 5, Dungeon));
	CHECK(links.IsFollowing(Gm, Anna, Here));
	CHECK_FALSE(links.IsFollowing(Gm, Berta, Here));
	CHECK_FALSE(links.IsFollowing(OtherGm, Anna, Here));

	// The game master logged out here and follows again from there.
	links.AddFollower(Berta, Gm, Here);
	links.AddFollower(Berta, Gm, There);
	links.RemoveFollower(Berta, Gm, Here);
	CHECK(links.GetFollowers(Berta) == FollowLinks::Followers{ { Gm, There } });
	links.RemoveFollower(Berta, Gm, There);
	CHECK(links.GetFollowers(Berta).empty());
}

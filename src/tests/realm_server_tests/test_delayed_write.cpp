// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Action bars are written a while after a change. If they never are, a crash costs the player the whole evening's bar.

#include "catch.hpp"

#include "realm_server/sessions/delayed_write.h"

using namespace mmo;

TEST_CASE("Several changes are written once, counted from the first one", "[delayed_write]")
{
	DelayedWrite write{ 5000 };
	CHECK_FALSE(write.IsDue(1000));
	CHECK_FALSE(write.Take());

	write.OnChange(1000);
	write.OnChange(4000);
	CHECK_FALSE(write.IsDue(5999));
	CHECK(write.IsDue(6000));
	CHECK(write.Take());
	CHECK_FALSE(write.IsDue(100000));
	CHECK_FALSE(write.Take());

	write.OnChange(7000);
	CHECK_FALSE(write.IsDue(11999));
	CHECK(write.IsDue(12000));
}

TEST_CASE("A change is written at once if somebody leaves", "[delayed_write]")
{
	DelayedWrite write{ 5000 };
	write.OnChange(1000);
	CHECK(write.Take());
	CHECK_FALSE(write.IsDue(6000));
}

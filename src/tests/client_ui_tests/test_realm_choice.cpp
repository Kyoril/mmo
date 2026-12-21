// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "mmo_client/realm_choice.h"

using namespace mmo;

TEST_CASE("After the login the client connects to the realm played last", "[realm_choice]")
{
	CHECK(ChooseAutoConnectRealm({ 3, 7, 9 }, 7) == 7u);
	CHECK(ChooseAutoConnectRealm({ 7 }, 7) == 7u);
}

TEST_CASE("Without a last realm the only realm is no choice", "[realm_choice]")
{
	CHECK(ChooseAutoConnectRealm({ 3 }, -1) == 3u);
	CHECK(ChooseAutoConnectRealm({ 3 }, 7) == 3u);
}

TEST_CASE("Between several realms the player chooses", "[realm_choice]")
{
	CHECK_FALSE(ChooseAutoConnectRealm({ 3, 9 }, 7).has_value());
	CHECK_FALSE(ChooseAutoConnectRealm({ 3, 9 }, -1).has_value());
	CHECK_FALSE(ChooseAutoConnectRealm({}, 7).has_value());
}

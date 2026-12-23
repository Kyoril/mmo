// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "bot_core/bot_object_manager.h"

using namespace mmo;

TEST_CASE("Items of the old world are forgotten when the bot changes worlds", "[bot_objects]")
{
	BotObjectManager objects;

	BotItemState item;
	item.guid = 1;
	item.entry = 7;
	item.stackCount = 3;
	objects.AddOrUpdateItem(item);
	REQUIRE(objects.GetItemCountByEntry(7) == 3);

	// The new world spawns the same items under new guids.
	objects.Clear();
	item.guid = 2;
	objects.AddOrUpdateItem(item);

	CHECK(objects.GetItemCountByEntry(7) == 3);
}

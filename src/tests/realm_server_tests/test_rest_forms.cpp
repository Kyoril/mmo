// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_server/rest_forms.h"
#include "realm_server/services/placement/placement_messages.h"
#include "realm_server/services/placement/shard_directory.h"

using namespace mmo;

TEST_CASE("Only a complete id names a shard", "[rest_forms]")
{
	const InstanceId id = GenerateInstanceId();
	const String text = id.to_string();
	CHECK(ReadShardId({ { "id", text } }) == id);
	CHECK_FALSE(ReadShardId({}));
	CHECK_FALSE(ReadShardId({ { "id", "" } }));
	CHECK_FALSE(ReadShardId({ { "id", text.substr(0, 8) } }));
}

TEST_CASE("A countdown is a number of seconds", "[rest_forms]")
{
	const auto read = [](const String& text) { return ReadCountdown({ { "countdown", text } }); };
	CHECK(ReadCountdown({}) == ConfiguredCountdown);
	CHECK(read("0") == 0);
	CHECK(read("600") == 600);
	CHECK_FALSE(read(""));
	CHECK_FALSE(read("-1"));
	CHECK_FALSE(read("1x"));
	CHECK_FALSE(read("4294967296"));

	// This number stands for the configured time.
	CHECK_FALSE(read("4294967295"));
}

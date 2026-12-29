// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "realm_load/load_options.h"

#include <vector>

using namespace mmo;

namespace
{
	std::optional<LoadOptions> Parse(std::vector<const char*> arguments, String& error)
	{
		arguments.insert(arguments.begin(), "realm_load");
		return ParseOptions(static_cast<int>(arguments.size()), arguments.data(), error);
	}
}

TEST_CASE("The options of a load run are read", "[load_options]")
{
	String error;
	const auto options = Parse({ "--clients", "250", "--realm", "localhost:18129", "--data", "some folder", "--save-seconds", "5",
		"--relog-seconds", "0", "--group-size", "3" }, error);
	REQUIRE(options);
	CHECK(options->mode == LoadOptions::Mode::Measure);
	CHECK(options->clients == 250);
	REQUIRE(options->realms.size() == 1);
	CHECK(options->realms[0].host == "localhost");
	CHECK(options->realms[0].port == 18129);
	CHECK(options->dataFolder == "some folder");
	CHECK(options->profile[LoadAction::Save] == 5000);
	CHECK(options->profile[LoadAction::Relog] == 0);
	CHECK(options->profile[LoadAction::GroupUpdate] == 3000);
	CHECK(options->profile.groupSize == 3);

	const auto check = Parse({ "--check-node", "--nodes", "1" }, error);
	REQUIRE(check);
	CHECK(check->mode == LoadOptions::Mode::CheckNode);
	CHECK(check->nodes == 1);
}

TEST_CASE("Whole workers are played against a hub", "[load_options]")
{
	String error;
	const auto options = Parse({ "--play-workers", "20", "--maps", "20", "--first-character", "12", "--save-seconds", "5" }, error);
	REQUIRE(options);
	CHECK(options->mode == LoadOptions::Mode::MeasureHub);
	CHECK(options->playedWorkers == 20);
	CHECK(options->maps == 20);
	CHECK(options->firstCharacter == 12);

	// Members of a group begin on the same map. Of two maps everybody takes the first, as played clients do.
	CHECK(options->GetFirstMapOf(4) == 0);
	CHECK(options->GetFirstMapOf(5) == 1);
	CHECK(options->GetFirstMapOf(104) == 0);
	CHECK(LoadOptions().GetFirstMapOf(5) == 0);

	CHECK_FALSE(Parse({ "--play-workers", "0" }, error));
	CHECK_FALSE(Parse({ "--maps", "1" }, error));
}

TEST_CASE("Logins with a password are played against the login server alone", "[load_options]")
{
	String error;
	const auto options = Parse({ "--password-logins", "170", "--clients", "2000", "--login", "127.0.0.1:23724" }, error);
	REQUIRE(options);
	CHECK(options->mode == LoadOptions::Mode::PasswordLogins);
	CHECK(options->loginsPerSecond == 170);
	CHECK(options->login.port == 23724);

	CHECK_FALSE(Parse({ "--password-logins", "0" }, error));
	CHECK_FALSE(Parse({ "--login", "23724" }, error));
}

TEST_CASE("A played worker can disappear", "[load_options]")
{
	String error;
	CHECK(Parse({}, error)->loseWorkerAfter == 0);
	CHECK(Parse({ "--lose-worker-after", "10" }, error)->loseWorkerAfter == 10);
	CHECK_FALSE(Parse({ "--lose-worker-after", "0" }, error));
}

TEST_CASE("Clients spread over the workers of a realm", "[load_options]")
{
	String error;
	const auto options = Parse({ "--realm", "127.0.0.1:1,127.0.0.1:2" }, error);
	REQUIRE(options);
	REQUIRE(options->realms.size() == 2);
	CHECK(options->realms[0].port == 1);
	CHECK(options->realms[1].port == 2);

	// Neighbours form a group, so groups span workers.
	CHECK(options->GetRealmOf(0).port == 1);
	CHECK(options->GetRealmOf(1).port == 2);
	CHECK(options->GetRealmOf(2).port == 1);
	CHECK(Parse({}, error)->GetRealmOf(5).port == 8129);
}

TEST_CASE("Unknown and malformed options are refused with a reason", "[load_options]")
{
	const std::vector<std::vector<const char*>> wrong {
		{ "--client", "5" }, { "--clients" }, { "--clients", "0" }, { "--clients", "5x" }, { "--clients", "-5" },
		{ "--realm", "localhost" }, { "--realm", "localhost:0" }, { "--realm", "localhost:70000" }, { "--realm", ":80" }, { "--realm", "a:1," }, { "--realm", ",a:1" }, { "--realm", "a:1,,a:2" }, { "--realm", "" },
		{ "--save-seconds", "often" }, { "--dance-seconds", "5" }, { "--group-size", "6" }, { "--grouped-percent", "101" }, { "--data" } };

	for (const auto& arguments : wrong)
	{
		String error;
		CAPTURE(arguments[0], arguments.size() > 1 ? arguments[1] : "");
		CHECK_FALSE(Parse(arguments, error));
		CHECK(error.find(arguments[0]) != String::npos);
	}
}

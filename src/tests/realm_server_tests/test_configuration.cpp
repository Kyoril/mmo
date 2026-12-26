// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// A worker that starts with half of its settings would wait for a hub for ever, or send players nowhere.

#include "catch.hpp"

#include "log/default_log_levels.h"
#include "log/log_entry.h"
#include "realm_server/configuration.h"

#include <filesystem>
#include <fstream>
#include <optional>
#include <random>
#include <string>

using namespace mmo;

namespace
{
	const std::string Hash = "0123456789abcdef0123456789abcdef01234567";

	/// Loads a configuration file with the given lines in its section cluster.
	/// @returns Nothing if it is refused.
	std::optional<Configuration> LoadCluster(const std::string& lines)
	{
		// A name of its own: the suites of several checkouts may run at the same time.
		std::random_device random;
		const std::filesystem::path path = std::filesystem::temp_directory_path() / ("mmo_realm_server_test_" + std::to_string(random()) + ".cfg");
		{
			std::ofstream file(path);
			file << "version = " << Configuration::WorldConfigVersion << "\nplayerManager =\n(\n\tport = 9000\n)\n" << (lines.empty() ? "" : "cluster =\n(\n" + lines + "\n)\n");
		}
		Configuration configuration;
		const bool isLoaded = configuration.load(path.string());
		std::filesystem::remove(path);
		return isLoaded ? std::optional(configuration) : std::nullopt;
	}
}

TEST_CASE("Without a cluster section the realm is one process", "[configuration]")
{
	const std::optional<Configuration> configuration = LoadCluster("");
	REQUIRE(configuration);
	CHECK(configuration->cluster.role == RealmRole::All);
	CHECK(LoadCluster("\trole = \"all\"")->cluster.role == RealmRole::All);
	CHECK(LoadCluster("\trole = \"hub\"")->cluster.role == RealmRole::Hub);
}

TEST_CASE("An unknown role is refused", "[configuration]")
{
	String log;
	const scoped_connection logged{ g_DefaultLog.signal().connect([&log](const LogEntry& entry) { log += entry.message; }) };
	CHECK_FALSE(LoadCluster("\trole = \"master\""));
	for (const char* const role : { "all", "hub", "worker", "master" })
	{
		CHECK(log.find(role) != String::npos);
	}
}

TEST_CASE("A worker needs hub, name, password and client address", "[configuration]")
{
	const std::vector<std::string> needed{ "\thubAddress = \"10.0.0.1\"", "\tname = \"worker1\"", "\tpasswordHash = \"" + Hash + "\"", "\tclientAddress = \"play.example\"" };
	const auto load = [](const std::vector<std::string>& settings)
	{
		std::string lines = "\trole = \"worker\"";
		for (const std::string& setting : settings)
		{
			lines += ",\n" + setting;
		}
		return LoadCluster(lines);
	};

	const std::optional<Configuration> worker = load(needed);
	REQUIRE(worker);
	const ClusterSettings& cluster = worker->cluster;
	CHECK(cluster.role == RealmRole::Worker);
	CHECK(cluster.hubAddress == "10.0.0.1");
	CHECK(cluster.hubPort == 6280);
	CHECK(cluster.name == "worker1");
	CHECK(cluster.passwordHash == Hash);
	CHECK(cluster.clientAddress == "play.example");
	CHECK(cluster.internalAddress.empty());

	// The port of the players, unless it is another one from outside.
	CHECK(cluster.clientPort == 9000);
	std::vector<std::string> mapped = needed;
	mapped.push_back("\tclientPort = 9100");
	CHECK(load(mapped)->cluster.clientPort == 9100);

	for (size_t i = 0; i < needed.size(); ++i)
	{
		CAPTURE(needed[i]);
		std::vector<std::string> incomplete = needed;
		incomplete.erase(incomplete.begin() + i);
		CHECK_FALSE(load(incomplete));
	}

	std::vector<std::string> wrongHash = needed;
	wrongHash[2] = "\tpasswordHash = \"secret\"";
	CHECK_FALSE(load(wrongHash));
}

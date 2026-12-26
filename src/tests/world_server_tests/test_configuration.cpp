// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "world_server/configuration.h"

#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace mmo;

namespace
{
	/// Loads a configuration file with the given sections after the version.
	Configuration LoadConfiguration(const std::string& sections)
	{
		// A name of its own: the suites of several checkouts may run at the same time.
		std::random_device random;
		const std::filesystem::path path = std::filesystem::temp_directory_path() / ("mmo_world_server_test_" + std::to_string(random()) + ".cfg");
		{
			std::ofstream file(path);
			file << "version = " << Configuration::WorldConfigVersion << "\nworldConfig =\n(\n\thostedMaps = {0}\n)\n" << sections;
		}
		Configuration configuration;
		REQUIRE(configuration.load(path.string()));
		std::filesystem::remove(path);
		return configuration;
	}
}

TEST_CASE("Without a public address players come through the realm", "[world_configuration]")
{
	const Configuration configuration = LoadConfiguration("");
	CHECK(configuration.playerPublicAddress.empty());
	CHECK(configuration.playerPort == 8140);
	CHECK(configuration.GetPlayerPublicPort() == 8140);
}

TEST_CASE("The public port follows the port unless it is set", "[world_configuration]")
{
	const Configuration same = LoadConfiguration("playerServer =\n(\n\tport = 9000\n\tpublicAddress = \"node.example\"\n)\n");
	CHECK(same.playerPort == 9000);
	CHECK(same.playerPublicAddress == "node.example");
	CHECK(same.GetPlayerPublicPort() == 9000);

	const Configuration mapped = LoadConfiguration("playerServer =\n(\n\tport = 9000\n\tpublicAddress = \"node.example\"\n\tpublicPort = 9100\n)\n");
	CHECK(mapped.playerPort == 9000);
	CHECK(mapped.GetPlayerPublicPort() == 9100);
}

TEST_CASE("Packets to players are collected for 10 ms unless set otherwise", "[world_configuration]")
{
	CHECK(LoadConfiguration("").playerSendIntervalMs == 10);
	CHECK(LoadConfiguration("playerServer =\n(\n\tsendIntervalMs = 0\n)\n").playerSendIntervalMs == 0);
}

TEST_CASE("Characters are saved every minute unless set otherwise", "[world_configuration]")
{
	CHECK(LoadConfiguration("").characterSaveSeconds == 60);
	CHECK(LoadConfiguration("playerManager =\n(\n\tmaxCount = 100\n\tcharacterSaveSeconds = 120\n)\n").characterSaveSeconds == 120);
}

TEST_CASE("The server listens on every interface unless set otherwise", "[world_configuration]")
{
	CHECK(LoadConfiguration("").bindAddress == "0.0.0.0");
	CHECK(LoadConfiguration("bindAddress = \"127.0.0.1\"\n").bindAddress == "127.0.0.1");
}

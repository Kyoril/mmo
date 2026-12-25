// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "load_schedule.h"

#include <optional>
#include <vector>

namespace mmo
{
	/// Address of a server.
	struct ServerAddress
	{
		String host;
		uint16 port = 0;
	};

	/// What the tool is asked to do.
	struct LoadOptions
	{
		enum class Mode : uint8
		{
			/// Play clients and nodes, then report.
			Measure,
			/// Only connect one node, to see whether the realm accepts it.
			CheckNode,
			/// Create the character that is copied for all clients.
			Prepare
		};

		Mode mode = Mode::Measure;
		uint32 clients = 1000;
		uint32 nodes = 4;
		uint32 loginsPerSecond = 50;
		uint32 seconds = 60;
		/// Where clients connect to: the realm, or each of its workers. Never empty.
		std::vector<ServerAddress> realms { { "127.0.0.1", 8129 } };
		/// Where world nodes connect to.
		ServerAddress world { "127.0.0.1", 6280 };
		/// Folder with the game data the realm uses as well.
		String dataFolder;
		/// File to write the report to. Empty: only to the console.
		String reportFile;
		LoadProfile profile;

		/// Gets where a client connects to.
		[[nodiscard]] const ServerAddress& GetRealmOf(const uint32 client) const { return realms[client % realms.size()]; }
	};

	/// Reads the command line.
	/// @param argc, argv As passed to main, including the name of the program.
	/// @param error Receives what is wrong with it.
	/// @returns The options, or nothing if the command line is wrong.
	[[nodiscard]] std::optional<LoadOptions> ParseOptions(int argc, const char* const* argv, String& error);
}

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
			Prepare,
			/// Play whole workers and nodes against a hub, then report.
			MeasureHub,
			/// Log in at the login server with passwords, then report.
			PasswordLogins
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
		/// Where the login server waits for players.
		ServerAddress login { "127.0.0.1", 3724 };
		/// Folder with the game data the realm uses as well.
		String dataFolder;
		/// File to write the report to. Empty: only to the console.
		String reportFile;
		LoadProfile profile;

		/// With MeasureHub: how many workers are played.
		uint32 playedWorkers = 0;
		/// With MeasureHub: how many maps the players are on.
		uint32 maps = 2;
		/// With MeasureHub: the character of the first client. The others follow.
		uint64 firstCharacter = 1;
		/// With MeasureHub: how many seconds into the measurement the last worker disappears with its players, 0 for never.
		uint32 loseWorkerAfter = 0;

		/// Gets which of the maps a client begins on. Of two maps everybody takes the first, where all played clients begin as well.
		/// Otherwise the groups spread.
		[[nodiscard]] uint32 GetFirstMapOf(const uint32 client) const { return maps > 2 ? client / profile.groupSize % maps : 0; }

		/// Gets where a client connects to.
		[[nodiscard]] const ServerAddress& GetRealmOf(const uint32 client) const { return realms[client % realms.size()]; }
	};

	/// Reads the command line.
	/// @param argc, argv As passed to main, including the name of the program.
	/// @param error Receives what is wrong with it.
	/// @returns The options, or nothing if the command line is wrong.
	[[nodiscard]] std::optional<LoadOptions> ParseOptions(int argc, const char* const* argv, String& error);
}

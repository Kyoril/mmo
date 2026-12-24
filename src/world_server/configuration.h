// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "simple_file_format/sff_write_table.h"
#include "base/typedefs.h"

#include <set>

namespace mmo
{
	/// Manages the login server configuration.
	struct Configuration
	{
		/// Config file version: used to detect new configuration files
		static const uint32 WorldConfigVersion;

		/// Maximum number of player connections.
		size_t maxPlayers;

		/// The port to be used for a mysql connection.
		uint16 mysqlPort;
		/// The mysql server host address (ip or dns).
		String mysqlHost;
		/// The mysql user to be used.
		String mysqlUser;
		/// The mysql user password to be used.
		String mysqlPassword;
		/// The mysql database to be used.
		String mysqlDatabase;

		/// Indicates whether or not file logging is enabled.
		bool isLogActive;
		/// File name of the log file.
		String logFileName;
		/// If enabled, the log contents will be buffered before they are written to
		/// the file, which could be more efficient..
		bool isLogFileBuffering;

		/// Whether crash reports left by earlier runs are uploaded to the crash API on start.
		bool crashReportEnabled{ true };
		/// Base url of the crash API (https://host[:port][/prefix]); reports go to <prefix>/api/reports.
		/// file://<dir> writes each upload into that directory instead (tests).
		String crashReportApiUrl{ "https://error.mmo-dev.net" };

		/// IPv4 address all ports of this server are opened on. The default opens them on every network
		/// interface; test stacks use 127.0.0.1, for which Windows Firewall never asks.
		String bindAddress{ "0.0.0.0" };

		/// The port to be used for a web connection.
		uint16 webPort;
		/// The port to be used for an ssl web connection.
		uint16 webSSLPort;
		/// The user name of the web user.
		String webUser;
		/// The password for the web user.
		String webPassword;

		/// The ip address or dns name of the login server to use.
		String realmServerAddress;
		/// The port of the login server to use.
		uint16 realmServerPort;
		/// Set of hosted map ids.
		std::set<uint64> hostedMaps;
		/// Authentication name of the world node at the realm server.
		String realmServerAuthName;
		/// Password of the world node at the realm server.
		String realmServerPassword;

		/// Seconds between two regular saves of a character, 0 for none. What happened since the last save is
		/// lost when the node crashes.
		uint32 characterSaveSeconds{ 60 };

		/// Port on which this node listens for players that connect to it directly.
		uint16 playerPort{ 8140 };
		/// Address (ip or dns name) under which players reach this node. Empty: the node opens no port
		/// and its players' packets go through the realm.
		String playerPublicAddress;
		/// Port under which players reach this node, if it differs from playerPort. 0: the same.
		uint16 playerPublicPort{ 0 };
		/// Milliseconds for which packets to a player who is connected directly are collected, to be sent together.
		uint32 playerSendIntervalMs{ 10 };

		/// Gets the port players connect to.
		uint16 GetPlayerPublicPort() const { return playerPublicPort != 0 ? playerPublicPort : playerPort; }

		/// Root data folder used by the world server.
		String dataFolder;
		/// Root map data folder used by the world server (nav mesh / .map / .nav files).
		String mapFolder;
		/// Path to the world asset data folder (Worlds/, Meshes/, etc.).
		/// Required for server-side line-of-sight collision geometry loading.
		/// Typically points to the same directory as the client's data/client folder.
		/// Leave empty to disable geometry-based LOS (all LOS calls will return unblocked).
		String worldDataFolder;
		/// Root folder used by the world server for scripts.
		String scriptFolder;
		/// Whether to watch the data folders for changes.
		bool watchDataForChanges;

		/// @brief Minimum fall distance in meters before fall damage starts being applied.
		float fallDamageMinHeight{ 5.0f };

		/// @brief Fall distance in meters at which fall damage becomes lethal (100% of max HP).
		float fallDamageLethalHeight{ 40.0f };

		/// @brief Hour of day [0, 23] (UTC/server time) at which daily quests reset.
		uint32 dailyQuestResetHour{ 3 };

		/// @brief Whether players may file in-game bug reports through this node.
		bool bugReportEnabled{ false };

		/// @brief Base url of the central bug API (https://host[:port][/prefix]), or file://<dir> to
		///        write every report as a JSON file instead (tests).
		String bugReportApiUrl{ "https://error.mmo-dev.net" };

		/// @brief Ingest key of the bug API, sent as X-Api-Key.
		String bugReportApiKey;

		/// @brief Weekday [0 = Sunday, 6 = Saturday] on which weekly quests reset.
		uint32 weeklyQuestResetWeekday{ 3 };

		/// @brief Hour of day [0, 23] (UTC/server time) at which weekly quests reset.
		uint32 weeklyQuestResetHour{ 3 };

		/// Creates a configuration instance with default values.
		explicit Configuration();
		/// Loads configuration values from the given file.
		bool load(const String &fileName);
		/// Saves configuration values to the given file.
		bool save(const String &fileName);
	};
}

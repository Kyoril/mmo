// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "services/placement/shard_assignment.h"

#include "simple_file_format/sff_write_table.h"
#include "base/typedefs.h"

namespace mmo
{
	/// Manages the login server configuration.
	struct Configuration
	{
		/// Config file version: used to detect new configuration files
		static const uint32 WorldConfigVersion;

		/// The port to be used by game clients to log in.
		uint16 playerPort;
		/// The port to be used by world nodes to log in.
		uint16 worldPort;
		/// Maximum number of player connections.
		size_t maxPlayers;
		/// Maximum number of world node connections.
		size_t maxWorlds;

		/// How many shards a persistent map may have and how full they get.
		ShardLimits shards;

		/// How many characters share a room of a chat channel. A channel with more members has several rooms,
		/// which cannot read each other. 0 puts everybody into one room.
		uint32 channelRoomSize = 2000;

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
		/// Number of database connections to open.
		///
		/// Work is routed to a connection by an ordering key, so operations on the same character
		/// or account keep their order while unrelated entities run in parallel.
		///
		/// A new database call must supply that key (asyncRequestKeyed) if it touches an entity.
		/// Leaving one unkeyed while its neighbours are keyed puts it on a different connection,
		/// where it can reorder against them. See docs/testing-servers.md.
		size_t mysqlPoolSize;
		/// Path to where update files in the form of "YYYYMMDD_INDEX.sql" are stored.
		String mysqlUpdatePath;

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
		String loginServerAddress;
		/// The port of the login server to use.
		uint16 loginServerPort;
		/// The name of the realm used to authenticate at the login server.
		String realmName;
		/// The password hash of the realm used to authenticate at the login server.
		String realmPasswordHash;

		/// Root data folder used by the realm server.
		String dataFolder;
		/// Whether to watch the data folder for changes.
		bool watchDataForChanges;


		/// Creates a configuration instance with default values.
		explicit Configuration();
		/// Loads configuration values from the given file.
		bool load(const String &fileName);
		/// Saves configuration values to the given file.
		bool save(const String &fileName);
	};
}

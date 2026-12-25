// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "configuration.h"

#include "simple_file_format/sff_write.h"
#include "simple_file_format/sff_read_tree.h"
#include "simple_file_format/sff_load_file.h"
#include "base/constants.h"
#include "log/default_log_levels.h"
#include "base/filesystem.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <limits>
#include <optional>
#include <utility>


namespace mmo
{
	const uint32 Configuration::WorldConfigVersion = 0x01;

	namespace detail
	{
		template <class Table>
		bool parseBoolean(const Table& table, const String& name, bool defaultValue)
		{
			return table.getInteger(name, static_cast<unsigned>(defaultValue)) != 0;
		}

		std::optional<RealmRole> ParseRole(const String& name)
		{
			if (name == "all")
			{
				return RealmRole::All;
			}
			if (name == "hub")
			{
				return RealmRole::Hub;
			}
			if (name == "worker")
			{
				return RealmRole::Worker;
			}
			return std::nullopt;
		}

		/// Checks the settings a worker cannot do without.
		bool CheckWorker(const ClusterSettings& cluster)
		{
			bool isComplete = true;
			for (const auto& [name, value] : { std::pair("hubAddress", &cluster.hubAddress), std::pair("name", &cluster.name),
				std::pair("passwordHash", &cluster.passwordHash), std::pair("clientAddress", &cluster.clientAddress) })
			{
				if (value->empty())
				{
					ELOG("A realm worker needs the setting '" << name << "' in the section 'cluster' of the config file");
					isComplete = false;
				}
			}

			const String& hash = cluster.passwordHash;
			if (!hash.empty() && (hash.size() != 40 || !std::ranges::all_of(hash, [](const unsigned char letter) { return std::isxdigit(letter) != 0; })))
			{
				ELOG("The setting 'passwordHash' in the section 'cluster' of the config file has to be a SHA1 hash of 40 hexadecimal digits");
				isComplete = false;
			}
			return isComplete;
		}
	}

	Configuration::Configuration()
		: playerPort(mmo::constants::DefaultRealmPlayerPort)
        , worldPort(mmo::constants::DefaultRealmWorldPort)
		, maxPlayers((std::numeric_limits<decltype(maxPlayers)>::max)())
		, maxWorlds(constants::MaxRealmCount)
		, mysqlPort(mmo::constants::DefaultMySQLPort)
		, mysqlHost("127.0.0.1")
		, mysqlUser("mmo")
		, mysqlPassword("")
		, mysqlDatabase("mmo_realm_01")
		, mysqlPoolSize(4)
		, mysqlUpdatePath("updates/realm")
		, isLogActive(true)
		, logFileName("logs/realm_01")
		, isLogFileBuffering(false)
		, webPort(8092)
		, webSSLPort(8093)
		, webUser("mmo-web")
		, webPassword("test")
		, loginServerAddress("127.0.0.1")
		, loginServerPort(constants::DefaultLoginRealmPort)
		, realmName("YOUR_REALM_NAME_HERE")
		, realmPasswordHash("0000000000000000000000000000000000000000")
		, dataFolder("data")
		, watchDataForChanges(true)
	{
	}

	bool Configuration::load(const String &fileName)
	{
		typedef String::const_iterator Iterator;
		typedef sff::read::tree::Table<Iterator> Table;

		Table global;
		std::string fileContent;

		std::ifstream file(fileName, std::ios::binary);
		if (!file)
		{
			if (save(fileName))
			{
				ILOG("Saved default settings as " << fileName);
			}
			else
			{
				ELOG("Could not save default settings as " << fileName);
			}

			return false;
		}

		try
		{
			sff::loadTableFromFile(global, fileContent, file);

			// Read config version
			uint32 fileVersion = 0;
			if (!global.tryGetInteger("version", fileVersion) ||
				fileVersion != WorldConfigVersion)
			{
				file.close();

				if (save(fileName + ".updated"))
				{
					ILOG("Saved updated settings with default values as " << fileName << ".updated");
					ILOG("Please insert values from the old setting file manually and rename the file.");
				}
				else
				{
					ELOG("Could not save updated default settings as " << fileName << ".updated");
				}

				return false;
			}

			bindAddress = global.getString("bindAddress", bindAddress);

			if (const Table *const mysqlDatabaseTable = global.getTable("mysqlDatabase"))
			{
				mysqlPort = mysqlDatabaseTable->getInteger("port", mysqlPort);
				mysqlHost = mysqlDatabaseTable->getString("host", mysqlHost);
				mysqlUser = mysqlDatabaseTable->getString("user", mysqlUser);
				mysqlPassword = mysqlDatabaseTable->getString("password", mysqlPassword);
				mysqlDatabase = mysqlDatabaseTable->getString("database", mysqlDatabase);
				mysqlUpdatePath = mysqlDatabaseTable->getString("updatePath", mysqlUpdatePath);
				mysqlPoolSize = static_cast<size_t>(mysqlDatabaseTable->getInteger("poolSize", static_cast<int>(mysqlPoolSize)));
			}

			if (const Table *const realmConfig = global.getTable("realmConfig"))
			{
				loginServerAddress = realmConfig->getString("loginServerAddress", loginServerAddress);
				loginServerPort = realmConfig->getInteger("loginServerPort", loginServerPort);
				realmName = realmConfig->getString("realmName", realmName);
				realmPasswordHash = realmConfig->getString("realmPasswordHash", realmPasswordHash);
			}
			else
			{
				WLOG("Could not find the 'realmConfig' section in the config file! This section is required! "
					"Realm authentication will most likely fail now.");
			}

			if (const Table *const mysqlDatabaseTable = global.getTable("webServer"))
			{
				webPort = mysqlDatabaseTable->getInteger("port", webPort);
				webSSLPort = mysqlDatabaseTable->getInteger("ssl_port", webSSLPort);
				webUser = mysqlDatabaseTable->getString("user", webUser);
				webPassword = mysqlDatabaseTable->getString("password", webPassword);
			}

			if (const Table *const playerManager = global.getTable("playerManager"))
			{
				playerPort = playerManager->getInteger("port", playerPort);
				maxPlayers = playerManager->getInteger("maxCount", maxPlayers);
			}

			if (const Table *const worldManager = global.getTable("worldManager"))
			{
				worldPort = worldManager->getInteger("port", worldPort);
				maxWorlds = worldManager->getInteger("maxCount", maxWorlds);
			}

			cluster.hubPort = constants::DefaultRealmWorldPort;
			if (const Table* const clusterTable = global.getTable("cluster"))
			{
				const String role = clusterTable->getString("role", "all");
				const std::optional<RealmRole> parsedRole = detail::ParseRole(role);
				if (!parsedRole)
				{
					ELOG("Unknown role '" << role << "' in the section 'cluster' of the config file, it has to be 'all', 'hub' or 'worker'");
					return false;
				}
				cluster.role = *parsedRole;
				cluster.hubAddress = clusterTable->getString("hubAddress", cluster.hubAddress);
				cluster.hubPort = clusterTable->getInteger("hubPort", cluster.hubPort);
				cluster.name = clusterTable->getString("name", cluster.name);
				cluster.passwordHash = clusterTable->getString("passwordHash", cluster.passwordHash);
				cluster.clientAddress = clusterTable->getString("clientAddress", cluster.clientAddress);
				cluster.clientPort = clusterTable->getInteger("clientPort", cluster.clientPort);
				cluster.internalAddress = clusterTable->getString("internalAddress", cluster.internalAddress);
			}
			if (cluster.clientPort == 0)
			{
				cluster.clientPort = playerPort;
			}
			if (cluster.role == RealmRole::Worker && !detail::CheckWorker(cluster))
			{
				return false;
			}

			if (const Table* const chatTable = global.getTable("chat"))
			{
				channelRoomSize = chatTable->getInteger("channelRoomSize", channelRoomSize);
			}

			if (const Table* const shardTable = global.getTable("shards"))
			{
				shards.maxShardsPerMap = shardTable->getInteger("maxPerMap", shards.maxShardsPerMap);
				shards.softLimit = shardTable->getInteger("softLimit", shards.softLimit);
				shards.hardLimit = shardTable->getInteger("hardLimit", shards.hardLimit);
				shards.emptyShardTimeout = constants::OneSecond * shardTable->getInteger("emptyTimeoutSeconds",
					static_cast<uint32>(shards.emptyShardTimeout / constants::OneSecond));
				shards.autoMerge = shardTable->getInteger("autoMerge", static_cast<uint32>(shards.autoMerge)) != 0;
				shards.mergeAfter = constants::OneSecond * shardTable->getInteger("mergeAfterSeconds",
					static_cast<uint32>(shards.mergeAfter / constants::OneSecond));
				shards.closeCountdown = constants::OneSecond * shardTable->getInteger("closeCountdownSeconds",
					static_cast<uint32>(shards.closeCountdown / constants::OneSecond));
				shards.moveRetryTime = constants::OneSecond * shardTable->getInteger("moveRetrySeconds",
					static_cast<uint32>(shards.moveRetryTime / constants::OneSecond));
			}

			if (const Table* const folders = global.getTable("folders"))
			{
				dataFolder = folders->getString("data", dataFolder);
				watchDataForChanges = detail::parseBoolean(*folders, "watchDataForChanges", watchDataForChanges);
			}

			if (const Table *const log = global.getTable("log"))
			{
				isLogActive = log->getInteger("active", static_cast<unsigned>(isLogActive)) != 0;
				logFileName = log->getString("fileName", logFileName);
				isLogFileBuffering = log->getInteger("buffering", static_cast<unsigned>(isLogFileBuffering)) != 0;
			}

			if (const Table* const crashReport = global.getTable("crashReport"))
			{
				crashReportEnabled = crashReport->getInteger("enabled", static_cast<unsigned>(crashReportEnabled)) != 0;
				crashReportApiUrl = crashReport->getString("apiUrl", crashReportApiUrl);
			}
		}
		catch (const sff::read::ParseException<Iterator> &e)
		{
			const auto line = std::count<Iterator>(fileContent.begin(), e.position.begin, '\n');
			ELOG("Error in config: " << e.what());
			ELOG("Line " << (line + 1) << ": " << e.position.str());
			return false;
		}

		return true;
	}

	bool Configuration::save(const String &fileName)
	{
		// Try to create directories
		try
		{
			std::filesystem::create_directories(
				std::filesystem::path(fileName).remove_filename());
		}
		catch (const std::filesystem::filesystem_error& e)
		{
			ELOG("Failed to create log directories: " << e.what() << "\n\tPath 1: " << e.path1() << "\n\tPath 2: " << e.path2());
		}

		std::ofstream file(fileName.c_str());
		if (!file)
		{
			return false;
		}

		typedef char Char;
		sff::write::File<Char> global(file, sff::write::MultiLine);

		// Save file version
		global.addKey("version", WorldConfigVersion);
		global.writer.newLine();
		global.addKey("bindAddress", bindAddress);
		global.writer.newLine();

		{
			sff::write::Table<Char> mysqlDatabaseTable(global, "mysqlDatabase", sff::write::MultiLine);
			mysqlDatabaseTable.addKey("port", mysqlPort);
			mysqlDatabaseTable.addKey("host", mysqlHost);
			mysqlDatabaseTable.addKey("user", mysqlUser);
			mysqlDatabaseTable.addKey("password", mysqlPassword);
			mysqlDatabaseTable.addKey("database", mysqlDatabase);
			mysqlDatabaseTable.addKey("updatePath", mysqlUpdatePath);
			mysqlDatabaseTable.addKey("poolSize", static_cast<int>(mysqlPoolSize));
			mysqlDatabaseTable.Finish();
		}

		global.writer.newLine();

		global.writer.lineComment(" **************************************************************************");
		global.writer.lineComment(" This section contains important realm configuration settings.");
		global.writer.lineComment(" The realmName and realmPasswordHash must be known to the login server in order for this realm to authenticate.");
		global.writer.lineComment(" The realm name is handled in uppercase letters and must be unique.");
		global.writer.lineComment(" The realm password hash is built as follows: sha1(UPPERCASE_REALM_NAME:UPPERCASE_REALM_PASSWORD)");
		global.writer.lineComment(" **************************************************************************");
		{
			sff::write::Table<Char> realmConfig(global, "realmConfig", sff::write::MultiLine);
			realmConfig.addKey("loginServerAddress", loginServerAddress);
			realmConfig.addKey("loginServerPort", loginServerPort);
			realmConfig.addKey("realmName", realmName);
			realmConfig.addKey("realmPasswordHash", realmPasswordHash);
			realmConfig.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> mysqlDatabaseTable(global, "webServer", sff::write::MultiLine);
			mysqlDatabaseTable.addKey("port", webPort);
			mysqlDatabaseTable.addKey("ssl_port", webSSLPort);
			mysqlDatabaseTable.addKey("user", webUser);
			mysqlDatabaseTable.addKey("password", webPassword);
			mysqlDatabaseTable.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> playerManager(global, "playerManager", sff::write::MultiLine);
			playerManager.addKey("port", playerPort);
			playerManager.addKey("maxCount", maxPlayers);
			playerManager.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> worldManager(global, "worldManager", sff::write::MultiLine);
			worldManager.addKey("port", worldPort);
			worldManager.addKey("maxCount", maxWorlds);
			worldManager.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> shardTable(global, "shards", sff::write::MultiLine);
			shardTable.addKey("maxPerMap", shards.maxShardsPerMap);
			shardTable.addKey("softLimit", shards.softLimit);
			shardTable.addKey("hardLimit", shards.hardLimit);
			shardTable.addKey("emptyTimeoutSeconds", static_cast<uint32>(shards.emptyShardTimeout / constants::OneSecond));
			shardTable.addKey("autoMerge", static_cast<uint32>(shards.autoMerge));
			shardTable.addKey("mergeAfterSeconds", static_cast<uint32>(shards.mergeAfter / constants::OneSecond));
			shardTable.addKey("closeCountdownSeconds", static_cast<uint32>(shards.closeCountdown / constants::OneSecond));
			shardTable.addKey("moveRetrySeconds", static_cast<uint32>(shards.moveRetryTime / constants::OneSecond));
			shardTable.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> chatTable(global, "chat", sff::write::MultiLine);
			chatTable.addKey("channelRoomSize", channelRoomSize);
			chatTable.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> log(global, "log", sff::write::MultiLine);
			log.addKey("active", static_cast<unsigned>(isLogActive));
			log.addKey("fileName", logFileName);
			log.addKey("buffering", isLogFileBuffering);
			log.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> crashReport(global, "crashReport", sff::write::MultiLine);
			crashReport.addKey("enabled", static_cast<unsigned>(crashReportEnabled));
			crashReport.addKey("apiUrl", crashReportApiUrl);
			crashReport.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> folders(global, "folders", sff::write::MultiLine);
			folders.addKey("data", dataFolder);
			folders.addKey("watchDataForChanges", watchDataForChanges);
			folders.Finish();
		}

		return true;
	}
}

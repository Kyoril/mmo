// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "configuration.h"

#include "simple_file_format/sff_write.h"
#include "simple_file_format/sff_read_tree.h"
#include "simple_file_format/sff_load_file.h"
#include "base/constants.h"
#include "log/default_log_levels.h"
#include "base/filesystem.h"

#include <fstream>
#include <limits>


namespace mmo
{
	const uint32 Configuration::WorldConfigVersion = 0x01;

	Configuration::Configuration()
		: maxPlayers(400)
		, mysqlPort(mmo::constants::DefaultMySQLPort)
		, mysqlHost("127.0.0.1")
		, mysqlUser("mmo")
		, mysqlPassword("")
		, mysqlDatabase("mmo_world_01")
		, isLogActive(true)
		, logFileName("logs/world_01")
		, isLogFileBuffering(false)
		, webPort(8094)
		, webSSLPort(8095)
		, webUser("mmo-web")
		, webPassword("test")
		, realmServerAddress("127.0.0.1")
		, realmServerPort(constants::DefaultRealmWorldPort)
		, realmServerAuthName("WorldNode01")
		, realmServerPassword("")
		, dataFolder("data")
		, mapFolder("nav")
		, worldDataFolder("")
		, scriptFolder("data/scripts")
		, watchDataForChanges(true)
	{
	}

	namespace detail
	{
		template <class Table>
		bool parseBoolean(const Table& table, const String& name, bool defaultValue)
		{
			return table.getInteger(name, static_cast<unsigned>(defaultValue)) != 0;
		}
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
			}

			if (const Table *const realmConfig = global.getTable("worldConfig"))
			{
				realmServerAddress = realmConfig->getString("realmServerAddress", realmServerAddress);
				realmServerPort = realmConfig->getInteger("realmServerPort", realmServerPort);

				realmServerAuthName = realmConfig->getString("realmServerAuthName", realmServerAuthName);
				realmServerPassword = realmConfig->getString("realmServerPassword", realmServerPassword);
				
				const auto* hostedMapsArr = realmConfig->getArray("hostedMaps");
				if (hostedMapsArr != nullptr)
				{
					for (size_t i = 0; i < hostedMapsArr->getSize(); ++i)
					{
						const auto mapId = hostedMapsArr->getOptionalInt<uint64>(i);
						if (mapId.has_value())
						{
							hostedMaps.insert(mapId.value());
						}
					}
				}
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
				maxPlayers = playerManager->getInteger("maxCount", maxPlayers);
				characterSaveSeconds = playerManager->getInteger("characterSaveSeconds", characterSaveSeconds);
			}

			if (const Table* const playerServer = global.getTable("playerServer"))
			{
				playerPort = playerServer->getInteger("port", playerPort);
				playerPublicAddress = playerServer->getString("publicAddress", playerPublicAddress);
				playerPublicPort = playerServer->getInteger("publicPort", playerPublicPort);
				playerSendIntervalMs = playerServer->getInteger("sendIntervalMs", playerSendIntervalMs);
			}

			if (const Table* const folders = global.getTable("folders"))
			{
				dataFolder = folders->getString("data", dataFolder);
				mapFolder = folders->getString("maps", mapFolder);
				worldDataFolder = folders->getString("worldData", worldDataFolder);
				scriptFolder = folders->getString("scripts", scriptFolder);
				watchDataForChanges = detail::parseBoolean(*folders, "watchDataForChanges", watchDataForChanges);
			}

			if (const Table* const gameplay = global.getTable("gameplay"))
			{
				fallDamageMinHeight = static_cast<float>(gameplay->getInteger("fallDamageMinHeight", static_cast<unsigned>(fallDamageMinHeight)));
				fallDamageLethalHeight = static_cast<float>(gameplay->getInteger("fallDamageLethalHeight", static_cast<unsigned>(fallDamageLethalHeight)));
				dailyQuestResetHour = gameplay->getInteger("dailyQuestResetHour", dailyQuestResetHour);
				weeklyQuestResetWeekday = gameplay->getInteger("weeklyQuestResetWeekday", weeklyQuestResetWeekday);
				weeklyQuestResetHour = gameplay->getInteger("weeklyQuestResetHour", weeklyQuestResetHour);
			}

			if (const Table* const bugReport = global.getTable("bugReport"))
			{
				bugReportEnabled = detail::parseBoolean(*bugReport, "enabled", bugReportEnabled);
				bugReportApiUrl = bugReport->getString("apiUrl", bugReportApiUrl);
				bugReportApiKey = bugReport->getString("apiKey", bugReportApiKey);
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
			mysqlDatabaseTable.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> realmConfig(global, "worldConfig", sff::write::MultiLine);
			realmConfig.addKey("realmServerAddress", realmServerAddress);
			realmConfig.addKey("realmServerPort", realmServerPort);
			realmConfig.addKey("realmServerAuthName", realmServerAuthName);
			realmConfig.addKey("realmServerPassword", realmServerPassword);

			sff::write::Array<Char> hostedMapsArr(realmConfig, "hostedMaps", sff::write::Comma);
			{
				hostedMapsArr.addElement(0);
			}
			
			hostedMapsArr.Finish();
			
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
			playerManager.addKey("maxCount", maxPlayers);
			playerManager.addKey("characterSaveSeconds", characterSaveSeconds);
			playerManager.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> playerServer(global, "playerServer", sff::write::MultiLine);
			playerServer.addKey("port", playerPort);
			playerServer.addKey("publicAddress", playerPublicAddress);
			playerServer.addKey("publicPort", playerPublicPort);
			playerServer.addKey("sendIntervalMs", playerSendIntervalMs);
			playerServer.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> folders(global, "folders", sff::write::MultiLine);
			folders.addKey("data", dataFolder);
			folders.addKey("maps", mapFolder);
			folders.addKey("worldData", worldDataFolder);
			folders.addKey("scripts", scriptFolder);
			folders.addKey("watchDataForChanges", watchDataForChanges);
			folders.Finish();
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
			sff::write::Table<Char> gameplay(global, "gameplay", sff::write::MultiLine);
			gameplay.addKey("fallDamageMinHeight", static_cast<unsigned>(fallDamageMinHeight));
			gameplay.addKey("fallDamageLethalHeight", static_cast<unsigned>(fallDamageLethalHeight));
			gameplay.addKey("dailyQuestResetHour", dailyQuestResetHour);
			gameplay.addKey("weeklyQuestResetWeekday", weeklyQuestResetWeekday);
			gameplay.addKey("weeklyQuestResetHour", weeklyQuestResetHour);
			gameplay.Finish();
		}

		global.writer.newLine();

		{
			sff::write::Table<Char> bugReport(global, "bugReport", sff::write::MultiLine);
			bugReport.addKey("enabled", static_cast<unsigned>(bugReportEnabled));
			bugReport.addKey("apiUrl", bugReportApiUrl);
			bugReport.addKey("apiKey", bugReportApiKey);
			bugReport.Finish();
		}

		return true;
	}
}

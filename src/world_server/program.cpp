// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "program.h"
#include "version.h"

#include "asio.hpp"

#include "log/log_std_stream.h"
#include "log/log_entry.h"
#include "log/default_log_levels.h"
#include "auth_protocol/auth_server.h"
#include "configuration.h"
#include "bug_report_service.h"
#include "subsystem_state.h"
#include "realm_connector.h"
#include "game_server/world/world_instance_manager.h"
#include "player_manager.h"
#include "game_server/condition_mgr.h"
#include "game_server/quest_reset.h"
#include "trigger_handler.h"
#include "lua_script_mgr.h"

#include <fstream>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <algorithm>
#include <vector>
#include <thread>
#include <functional>

#include "base/server_crash_handler.h"
#include "crash_upload/crash_report_sender.h"
#include "base/filesystem.h"
#include "base/timer_queue.h"
#include "network/bind_address.h"
#include "network/shutdown_signals.h"
#include "game_server/world/universe.h"
#include "proto_data/project.h"
#include "assets/asset_registry.h"
#include "group_manager.h"

namespace mmo
{
	bool Program::ShouldRestart = false;

	namespace
	{
		static std::string generateLogFileName(const std::string &prefix)
		{
			std::ostringstream logFileNameStrm;
			logFileNameStrm << prefix << "_";

			const auto timeT = time(nullptr);
			logFileNameStrm
				<< std::put_time(std::localtime(&timeT), "%Y-%b-%d_%H-%M-%S")
				<< logFileNameStrm.widen(' ')
				<< ".log";

			// Try to create log directory if not existing yet
			std::filesystem::create_directories(
				std::filesystem::path(logFileNameStrm.str()).remove_filename());

			return logFileNameStrm.str();
		}
	}

	int32 Program::run(const std::string& configFileName)
	{
		// This is the main ioService object
		asio::io_service ioService;

		// This is the main timer queue
		TimerQueue timerQueue{ ioService };

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Load config file
		/////////////////////////////////////////////////////////////////////////////////////////////////

		Configuration config;
		if (!config.load(configFileName))
		{
			return 1;
		}

		const std::optional<asio::ip::address> bindAddress = ParseBindAddress(config.bindAddress);
		if (!bindAddress)
		{
			ELOG("Invalid bindAddress '" << config.bindAddress << "' in the config file, an IPv4 address is needed");
			return 1;
		}

		// Apply the global quest reset schedule (daily/weekly).
		{
			QuestResetConfig questResetConfig;
			questResetConfig.dailyResetHour = config.dailyQuestResetHour;
			questResetConfig.weeklyResetWeekday = config.weeklyQuestResetWeekday;
			questResetConfig.weeklyResetHour = config.weeklyQuestResetHour;
			SetQuestResetConfig(questResetConfig);
		}

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// File log setup
		/////////////////////////////////////////////////////////////////////////////////////////////////

		std::string logFilePath;
		scoped_connection genericLogConnection;
		if (config.isLogActive)
		{
			auto logOptions = g_DefaultFileLogOptions;
			logOptions.alwaysFlush = !config.isLogFileBuffering;

			// Setup the log file connection after opening the log file
			logFilePath = generateLogFileName(config.logFileName);
			m_logFile.open(logFilePath.c_str(), std::ios::app);
			if (m_logFile)
			{
				genericLogConnection = g_DefaultLog.signal().connect(
					[this, logOptions](const LogEntry& entry)
					{
						printLogEntry(m_logFile, entry, logOptions);
					});
			}
		}

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Crash handler
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Installed once the log file exists so the handler can flush it, and torn down when this
		// scope ends so the flush callback never outlives the stream it captured.
		std::ostringstream versionText;
		versionText << Major << "." << Minor << "." << Build << "." << Revision << " (Commit: " << GitCommit << ")";
		const ServerCrashHandlerScope crashHandlerScope{ "world_server", config.logFileName, m_logFile, logFilePath, versionText.str() };

		// Display version infos
		ILOG("Version " << versionText.str());
		ILOG("Last Change: " << GitLastChange);

		// Hand the reports of earlier crashes to the crash API. Declared after the io_service the
		// outcomes are posted to, so its worker is joined before that service goes away.
		CrashReportSender crashReportSender{ CrashReportSender::Config{ config.crashReportEnabled, config.crashReportApiUrl, "world_server",
			ServerCrashHandlerScope::GetReportDirectory(config.logFileName), versionText.str(), config.realmServerAuthName },
			[&ioService](std::function<void()> work) { ioService.post(std::move(work)); } };
		crashReportSender.Start();

		// Load game data
		proto::Project project;
		if (!project.load(config.dataFolder))
		{
			ELOG("Failed to load project from folder '" << config.dataFolder << "'!");
			return 1;
		}

		ConditionMgr conditionMgr{ project.conditions };

		PlayerManager playerManager;
		GroupManager groupManager;
		TriggerHandler triggerHandler{ project, playerManager, timerQueue };

		// Initialize asset registry with the nav mesh data folder.
		AssetRegistry::Initialize(config.mapFolder, {});

		// Optionally add the world asset folder (Worlds/, Meshes/, etc.) so the server
		// can load collision geometry for line-of-sight checks.
		if (!config.worldDataFolder.empty())
		{
			ILOG("Loading world asset data from: " << config.worldDataFolder);
			AssetRegistry::AddArchivePackage(config.worldDataFolder);
		}
		else
		{
			WLOG("worldData folder not configured — server-side geometry LOS will be disabled. "
				"Set folders.worldData in the world server config to enable it.");
		}

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Database setup
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// TODO

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// World Instance manager setup
		/////////////////////////////////////////////////////////////////////////////////////////////////

		TimerQueue timer(ioService);
		Universe universe(ioService, timer);
		IdGenerator<uint64> objectIdGenerator(0x01);
		WorldInstanceManager worldInstanceManager{ ioService, universe, project, objectIdGenerator, triggerHandler, conditionMgr };

		// The shards of these maps open when the first player comes, who should not have to wait for the loading.
		for (const uint64 mapId : config.hostedMaps)
		{
			const proto::MapEntry* map = project.maps.getById(static_cast<uint32>(mapId));
			if (map && map->instancetype() == proto::MapEntry_MapInstanceType_GLOBAL)
			{
				worldInstanceManager.PrepareMap(map->id());
			}
		}

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Lua scripting setup
		/////////////////////////////////////////////////////////////////////////////////////////////////

		LuaScriptMgr luaScriptMgr;
		luaScriptMgr.LoadScripts(config.scriptFolder);

		// Inject script manager into newly created world instances
		worldInstanceManager.instanceCreated += [&worldInstanceManager, &luaScriptMgr](const InstanceId id)
		{
			if (auto* instance = worldInstanceManager.GetInstanceById(id))
			{
				instance->SetScriptMgr(&luaScriptMgr);
			}
		};

		// Delayed trigger continuations capture a raw pointer to their world instance; cancel
		// them when that instance is destroyed so they can't fire against a stale pointer.
		worldInstanceManager.instanceDestroyed += [&triggerHandler](const InstanceId id)
		{
			triggerHandler.OnWorldInstanceDestroyed(id);
		};

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Game service setup
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Bug reports. Declared before the realm connector, which subscribes to the subsystem
		// state: the connector (and its subscription) must be destroyed first.
		WorldSubsystemState subsystems;

		// Persistent pets need nothing of the node's configuration; the operator switch turns them off.
		subsystems.SetConfigEnabled(game::subsystem::Pets, true);
		BugReportService bugReports(ioService, subsystems, project, BugReportService::Config{
			config.bugReportEnabled, config.bugReportApiUrl, config.bugReportApiKey, config.realmServerAuthName });

		auto realmConnector =
			std::make_shared<RealmConnector>(
				std::ref(ioService), 
				std::ref(timerQueue), 
				std::cref(config.hostedMaps),
				std::ref(playerManager),
				std::ref(worldInstanceManager),
				project,
				conditionMgr,
				groupManager);
		if (!config.playerPublicAddress.empty() &&
			!realmConnector->AcceptPlayers(config.playerPort, *bindAddress, config.playerPublicAddress, config.GetPlayerPublicPort(),
				std::chrono::milliseconds(config.playerSendIntervalMs)))
		{
			return 1;
		}
		realmConnector->SetPlayerCapacity(static_cast<uint32>(std::min<size_t>(config.maxPlayers, std::numeric_limits<uint32>::max())));
		realmConnector->SetCharacterSaveInterval(config.characterSaveSeconds * constants::OneSecond);
		realmConnector->SetFallDamageConfig(config.fallDamageMinHeight, config.fallDamageLethalHeight);
		realmConnector->SetBugReporting(subsystems, bugReports);
		realmConnector->Login(config.realmServerAddress, config.realmServerPort, config.realmServerAuthName, config.realmServerPassword);
		realmConnector->Update();
		bugReports.Start();

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Create the web service
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// TODO

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Graceful shutdown
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Declared before the handler that captures it, so the handler can cancel its own wait.
		std::unique_ptr<asio::signal_set> shutdownSignals;

		// Shared by the signal handler and a realm-ordered shutdown; safe to call twice.
		bool worldStopped = false;
		const std::function<void()> stopWorld = [&ioService, &realmConnector, &worldInstanceManager, &shutdownSignals, &timerQueue, &timer, &bugReports, &worldStopped]()
		{
			if (worldStopped)
			{
				return;
			}
			worldStopped = true;

			ILOG("Stopping the world server cleanly");

			// Save first, while the instances still run. This closes the connections of the players and the port they
			// arrive on. The links to the realm stay until it has confirmed every save: on the realm-ordered path nobody
			// is left by now, but on SIGTERM (docker stop, which hits the realm and its world nodes at the same time) this
			// is what keeps the players' progress.
			realmConnector->Leave([&ioService, &timerQueue, &shutdownSignals]()
			{
				ILOG("The world node has left the realm");

				// Not from inside one of its own events. An armed timer is outstanding work of the io_service.
				asio::post(ioService, [&timerQueue]() { timerQueue.Stop(); });

				// The pending async_wait on the signal set is itself outstanding io_service work.
				// Left armed, the service would never run dry and ioService.run() would never return.
				if (shutdownSignals)
				{
					asio::error_code error;
					shutdownSignals->cancel(error);
				}
			});

			timer.Stop();

			// The world tick re-arms itself every 30ms, so it never stops being outstanding work
			// on its own. This is the one that kept the node alive after everything else was shut.
			worldInstanceManager.Stop();

			// The bug report health check re-arms a timer, and the uploader owns a thread.
			bugReports.Stop();
		};
		shutdownSignals = InstallShutdownHandler(ioService, [&stopWorld]() { stopWorld(); });

		// The realm's order arrives inside the realm connector's packet handler, and stopping ends
		// that very link, so it runs as its own handler instead.
		const scoped_connection realmShutdown{ realmConnector->shutdownRequested.connect([&ioService, &stopWorld]()
		{
			ioService.post([&stopWorld]() { stopWorld(); });
		}) };

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Launch worker threads
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Single-threaded on purpose. Cross-session access in this server goes through raw
		// pointers taken from the managers, which is only sound while one thread runs all of it.
		const auto maxNetworkThreads = 0u;
		ILOG("Running with " << maxNetworkThreads + 1 << " network threads");

		// Eventually generate worker threads
		std::vector<std::thread> networkThreads{ maxNetworkThreads };
		if (maxNetworkThreads > 0)
		{
			std::generate_n(networkThreads.begin(), maxNetworkThreads, [&ioService]() {
				return std::thread{ [&ioService] { ioService.run(); } };
			});
		}

		// Also run the io service on the main thread as well
		ioService.run();

		// Wait for network threads to finish execution
		for (auto& thread : networkThreads)
		{
			thread.join();
		}

		ILOG("World server stopped cleanly");

		return 0;
	}
}

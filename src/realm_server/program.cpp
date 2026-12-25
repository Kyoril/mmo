// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "program.h"

#include "configuration.h"
#include "hub.h"
#include "realm_context.h"
#include "realm_databases.h"
#include "repeating_timer.h"
#include "version.h"
#include "worker.h"
#include "messaging/message_bus.h"

#include "asio.hpp"

#include "assets/asset_registry.h"
#include "base/constants.h"
#include "base/server_crash_handler.h"
#include "base/timer_queue.h"
#include "crash_upload/crash_report_sender.h"
#include "log/default_log_levels.h"
#include "log/log_entry.h"
#include "log/log_std_stream.h"
#include "network/bind_address.h"
#include "network/shutdown_signals.h"
#include "proto_data/project.h"
#include "realm_link/link_port.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace mmo
{
	bool Program::ShouldRestart = false;

	namespace
	{
		/// Carries an interface type into makeWorker, which cannot take an explicit template
		/// argument because it is a lambda.
		template <class T>
		struct InterfaceTag
		{
			using type = T;
		};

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
					[this, logOptions](const LogEntry & entry)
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
		const ServerCrashHandlerScope crashHandlerScope{ "realm_server", config.logFileName, m_logFile, logFilePath, versionText.str() };

		// Display version infos
		ILOG("Version " << versionText.str());
		ILOG("Last Change: " << GitLastChange);

		// Hand the reports of earlier crashes to the crash API. Declared after the io_service the
		// outcomes are posted to, so its worker is joined before that service goes away.
		CrashReportSender crashReportSender{ CrashReportSender::Config{ config.crashReportEnabled, config.crashReportApiUrl, "realm_server",
			ServerCrashHandlerScope::GetReportDirectory(config.logFileName), versionText.str(), config.realmName },
			[&ioService](std::function<void()> work) { ioService.post(std::move(work)); } };
		crashReportSender.Start();

		// Load game data
		proto::Project project;
		if (!project.load(config.dataFolder))
		{
			ELOG("Failed to load project from folder '" << config.dataFolder << "'!");
			return 1;
		}

		AssetRegistry::Initialize(config.dataFolder, {});

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Hub and worker
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Told to end while the realm starts, it stops at the next step. Afterwards the way to end is stopRealm.
		bool isStopping = false;
		std::function<void()> stopRealm;
		const std::unique_ptr<asio::signal_set> shutdownSignals = InstallShutdownHandler(ioService, [&isStopping, &stopRealm]()
		{
			ILOG("Shutdown signal received - saving characters before stopping");
			isStopping = true;
			if (stopRealm)
			{
				stopRealm();
			}
		});

		// Declared before everything that queues database work or sends messages.
		const std::unique_ptr<RealmDatabases> databases = RealmDatabases::Open(config, project, ioService, true);
		if (!databases)
		{
			return 1;
		}

		std::unique_ptr<LinkPort> linkPort;
		try
		{
			linkPort = std::make_unique<LinkPort>(ioService, [&timerQueue]() { return timerQueue.GetNow(); }, config.worldPort, *bindAddress);
		}
		catch (const BindFailedException&)
		{
			ELOG("Could not bind on tcp port " << config.worldPort << "! Maybe there is another server instance running on this port?");
			return 1;
		}

		MessageBus messageBus{ [&ioService](std::function<void()> work) { ioService.post(std::move(work)); }, [&timerQueue]() { return timerQueue.GetNow(); }, false };
		const RepeatingTimer portTimer{ timerQueue, constants::OneSecond / 4, [&linkPort]() { linkPort->Update(); } };
		const RepeatingTimer requestTimer{ timerQueue, constants::OneSecond, [&messageBus]() { messageBus.Update(); } };

		// Keeps the io service alive while the realm has no outstanding io of its own.
		auto ioWork = std::make_unique<asio::io_context::work>(ioService);

		const RealmContext context{ ioService, timerQueue, config, project, messageBus, *linkPort, *bindAddress, isStopping };
		Hub hub{ context, *databases };
		if (!hub.IsUsable())
		{
			ELOG("No secure random numbers available, world nodes could not log in");
			return 1;
		}

		// Before the io service runs: a world node may log in while the hub loads.
		Worker worker{ context, *databases };
		hub.AddOwnWorker(messageBus.GetWorker().GetWorker());

		const auto close = [&]()
		{
			ILOG("Stopping the realm server cleanly");

			// Whatever stays open is outstanding work of the io service, which has to run dry: ioService.stop() would discard
			// the last packets instead of sending them. An armed timer counts, and so does the wait for a signal.
			linkPort->Stop();
			timerQueue.Stop();
			worker.Close();
			hub.Close();
			messageBus.Stop();
			asio::error_code error;
			shutdownSignals->cancel(error);
			ioWork.reset();

			// Last, so that nothing can still queue work. The pool finishes what is queued: character writes.
			databases->Stop();
		};

		if (hub.Load())
		{
			if (!hub.Open() || !worker.Open())
			{
				return 1;
			}

			// Hub and worker end one after the other: the players are logged out first, then the nodes are told to go. Until both
			// are done the database keeps running, so what the nodes send back is still written.
			stopRealm = [&hub]() { hub.StopNow(); };
			const auto running = std::make_shared<int>(2);
			const auto onFinished = [running, &ioService, &close]()
			{
				if (--*running == 0)
				{
					// Posted, because this comes from a timer and closing stops the timers.
					ioService.post(close);
				}
			};
			hub.finished.connect(onFinished);
			worker.finished.connect(onFinished);

			// One thread on purpose. Cross-session access throughout this server goes through raw Player pointers taken from the
			// managers, which is only sound while one thread runs all of it. See the threading note on PlayerManager.
			ILOG("The realm server is running");
		}
		else
		{
			close();
		}

		ioService.run();
		ILOG("Realm server stopped cleanly");
		return 0;
	}
}

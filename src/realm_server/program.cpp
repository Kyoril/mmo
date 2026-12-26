// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "program.h"

#include "configuration.h"
#include "hub.h"
#include "realm_context.h"
#include "realm_databases.h"
#include "repeating_timer.h"
#include "version.h"
#include "worker.h"
#include "messaging/hub_connector.h"
#include "messaging/message_bus.h"
#include "messaging/peer_links.h"

#include "asio.hpp"

#include "assets/asset_registry.h"
#include "base/constants.h"
#include "base/server_crash_handler.h"
#include "base/sha1.h"
#include "base/timer_queue.h"
#include "crash_upload/crash_report_sender.h"
#include "log/default_log_levels.h"
#include "log/log_entry.h"
#include "log/log_std_stream.h"
#include "network/bind_address.h"
#include "network/shutdown_signals.h"
#include "proto_data/project.h"
#include "realm_link/link_port.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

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

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Shutdown signals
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

		const bool hasHub = config.cluster.role != RealmRole::Worker;
		const bool hasWorker = config.cluster.role != RealmRole::Hub;
		const auto getNow = [&timerQueue]() { return timerQueue.GetNow(); };

		// Declared before everything that queues database work.
		std::unique_ptr<RealmDatabases> databases;
		std::unique_ptr<LinkPort> linkPort;
		try
		{
			linkPort = std::make_unique<LinkPort>(ioService, getNow, config.worldPort, *bindAddress);
		}
		catch (const BindFailedException&)
		{
			ELOG("Could not bind on tcp port " << config.worldPort << "! Maybe there is another server instance running on this port?");
			return 1;
		}

		MessageBus messageBus{ [&ioService](std::function<void()> work) { ioService.post(std::move(work)); }, getNow, false };
		if (!hasWorker)
		{
			messageBus.SetHub();
		}

		// Only a worker with a process of its own has links to the hub and to other workers.
		PeerLinks peerLinks{ ioService, messageBus, *linkPort, getNow };
		HubConnector hubConnector{ ioService, messageBus, getNow };
		const RepeatingTimer linkTimer{ timerQueue, constants::OneSecond / 4, [&linkPort, &hubConnector, &peerLinks]()
		{
			linkPort->Update();
			hubConnector.Update();
			peerLinks.Update();
		} };
		const RepeatingTimer requestTimer{ timerQueue, constants::OneSecond, [&messageBus]() { messageBus.Update(); } };

		// Keeps the io service alive while the realm has no outstanding io of its own.
		auto ioWork = std::make_unique<asio::io_context::work>(ioService);

		const RealmContext context{ ioService, timerQueue, config, project, messageBus, *linkPort, *bindAddress, isStopping };
		std::unique_ptr<HubRecords> hubRecords;
		std::unique_ptr<Hub> hub;
		std::unique_ptr<Worker> worker;
		int32 exitCode = 0;

		// A hub that is told to end leaves the realm to the next one, unless the realm itself ends.
		const auto isRealmOver = [&hub, hasWorker]() { return hasWorker || hub->IsRealmEnding(); };

		const auto close = [&]()
		{
			ILOG("Stopping the realm server cleanly");

			// Whatever stays open is outstanding work of the io service, which has to run dry: ioService.stop() would discard
			// the last packets instead of sending them. An armed timer counts, and so does the wait for a signal.
			linkPort->Stop();
			timerQueue.Stop();
			if (worker)
			{
				worker->Close();
			}
			if (hub)
			{
				hub->Close(isRealmOver());
			}
			peerLinks.Stop();
			hubConnector.Stop();
			messageBus.Stop();
			asio::error_code error;
			shutdownSignals->cancel(error);
			ioWork.reset();

			// Last, so that nothing can still queue work. The pool finishes what is queued: character writes.
			if (databases)
			{
				databases->Stop();
			}
		};
		const auto stopEarly = [&close, &ioService]()
		{
			close();
			ioService.run();
			ILOG("Realm server stopped cleanly");
			return 0;
		};

		if (!hasHub)
		{
			bool isLoggedIn = false;
			hubConnector.ready.connect([&isLoggedIn](const WorkerId self)
			{
				ILOG("The hub has let this process in as worker " << self);
				isLoggedIn = true;
			});
			hubConnector.adopted.connect([&worker](const WorkerId self)
			{
				ILOG("Another hub has taken this process over as worker " << self);
				worker->ReportToHub();
			});
			hubConnector.peersChanged.connect([&peerLinks](const std::vector<KnownPeer>& peers) { peerLinks.SetPeers(peers); });
			hubConnector.hubLost.connect([]() { WLOG("The hub is lost. The players of this worker go on playing without its services until it returns"); });
			hubConnector.hubReplaced.connect([&exitCode, &worker]()
			{
				// The realm goes on without its state, so everybody has to log in again. A new process does that best; the
				// exit code tells whoever watches over this one to start it.
				ELOG("The hub has forgotten this worker - saving characters before stopping");
				exitCode = 1;
				worker->StopWhenSaved();
			});

			const ClusterSettings& cluster = config.cluster;
			String name = cluster.name;
			std::ranges::transform(name, name.begin(), [](const unsigned char letter) { return static_cast<char>(std::toupper(letter)); });
			String passwordHash = cluster.passwordHash;
			ILOG("Waiting for the hub at " << cluster.hubAddress << ":" << cluster.hubPort);
			hubConnector.Login(cluster.hubAddress, cluster.hubPort, name, sha1ParseHex(passwordHash), cluster.internalAddress, config.worldPort);
			while (!isLoggedIn && !isStopping)
			{
				ioService.run_one();
			}
			if (isStopping)
			{
				return stopEarly();
			}

			// From here on until the worker exists the io service may not run: what the hub sends would find nobody.
		}

		// The hub brings the database up to date before it lets a worker in.
		databases = RealmDatabases::Open(config, project, ioService, hasHub);
		if (!databases)
		{
			return 1;
		}

		if (hasHub)
		{
			hubRecords = std::make_unique<HubRecords>(databases->hub, !hasWorker);
			hubRecords->Load();
			while (!hubRecords->IsLoaded() && !isStopping)
			{
				ioService.run_one();
			}
			if (isStopping)
			{
				return stopEarly();
			}
			hub = std::make_unique<Hub>(context, *databases, *hubRecords);
			if (!hub->IsUsable())
			{
				ELOG("No secure random numbers available, world nodes could not log in");
				return 1;
			}
		}
		if (hasWorker)
		{
			// Before the io service runs: a world node may log in while the hub loads.
			worker = std::make_unique<Worker>(context, *databases);
			if (hub)
			{
				hub->AddOwnWorker(messageBus.GetWorker().GetWorker());
			}
		}

		if (hub && !hub->Load())
		{
			return stopEarly();
		}
		if (hub && !hasWorker && !hub->OpenForWorkers())
		{
			return 1;
		}
		if (hub && !hub->Gather())
		{
			return stopEarly();
		}
		if ((hub && !hub->Open()) || (worker && !worker->Open()))
		{
			return 1;
		}

		// Whatever is in this process ends one after the other: the players are logged out first, then the nodes are told to go.
		// Until all of it is done the database keeps running, so what the nodes send back is still written.
		stopRealm = [&hub, &worker, &isRealmOver, &close, &ioService]()
		{
			if (hub && worker)
			{
				hub->StopNow();
			}
			else if (hub)
			{
				if (isRealmOver())
				{
					ILOG("The realm is shutting down already");
					return;
				}
				ILOG("Only the hub ends. Workers and world nodes go on without it and wait for the next one");
				ioService.post(close);
			}
			else
			{
				worker->StopWhenSaved();
			}
		};
		const auto running = std::make_shared<int32>((hub ? 1 : 0) + (worker ? 1 : 0));
		const auto onFinished = [running, &ioService, &close]()
		{
			if (--*running == 0)
			{
				// Posted, because this comes from a timer and closing stops the timers.
				ioService.post(close);
			}
		};
		if (hub)
		{
			hub->finished.connect(onFinished);
		}
		if (worker)
		{
			worker->finished.connect(onFinished);
		}

		// One thread on purpose. Cross-session access throughout this server goes through raw Player pointers taken from the
		// managers, which is only sound while one thread runs all of it. See the threading note on PlayerManager.
		ILOG("The realm server is running");
		ioService.run();
		ILOG("Realm server stopped cleanly");
		return exitCode;
	}
}

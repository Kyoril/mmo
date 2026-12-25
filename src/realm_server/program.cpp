// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "program.h"
#include "login_connector.h"
#include "services/gate/gate_service.h"
#include "sessions/character_administration.h"
#include "sessions/player_manager.h"
#include "messaging/message_bus.h"
#include "services/channels/channel_service.h"
#include "services/administration/account_deletion_service.h"
#include "services/directory/directory_service.h"
#include "services/friends/friend_service.h"
#include "services/groups/group_service.h"
#include "services/guilds/guild_service.h"
#include "services/operations/operations_service.h"
#include "services/placement/placement_service.h"
#include "sessions/player.h"
#include "sessions/world_manager.h"
#include "cluster_report.h"
#include "nodes/node_server.h"
#include "sessions/node_links.h"
#include "sessions/world.h"
#include "mysql_database.h"
#include "configuration.h"
#include "version.h"
#include "web_service.h"
#include "modules/bug_report_module.h"
#include "modules/friend_module.h"
#include "modules/group_module.h"
#include "modules/observer_module.h"
#include "modules/operations_module.h"
#include "modules/guild_module.h"
#include "modules/pet_module.h"
#include "modules/placement_module.h"
#include "modules/realm_module.h"
#include "modules/tutorial_module.h"
#include "modules/channel_module.h"
#include "sessions/realm_state.h"

#include "asio.hpp"

#include "log/log_std_stream.h"
#include "log/log_entry.h"
#include "log/default_log_levels.h"
#include "auth_protocol/auth_protocol.h"
#include "auth_protocol/auth_server.h"
#include "game_protocol/game_protocol.h"
#include "game_protocol/game_server.h"
#include "base/constants.h"
#include "base/server_crash_handler.h"
#include "crash_upload/crash_report_sender.h"
#include "base/filesystem.h"
#include "base/timer_queue.h"
#include "game/time_of_day.h"
#include "network/bind_address.h"
#include "network/shutdown_signals.h"
#include "base/database_pool.h"

#include "deps/cxxopts/cxxopts.hpp"

#include <fstream>
#include <sstream>
#include <chrono>
#include <iomanip>
#include <algorithm>
#include <vector>
#include <mutex>
#include <thread>

#include "assets/asset_registry.h"
#include "proto_data/project.h"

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

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Database setup
		/////////////////////////////////////////////////////////////////////////////////////////////////

		auto databasePool = DatabasePool<MySQLDatabase>::Create(config.mysqlPoolSize,
			[&config, &project](std::size_t index) -> std::unique_ptr<MySQLDatabase>
			{
				auto database = std::make_unique<MySQLDatabase>(mmo::mysql::DatabaseInfo{
					config.mysqlHost,
					config.mysqlPort,
					config.mysqlUser,
					config.mysqlPassword,
					config.mysqlDatabase,
					config.mysqlUpdatePath
					}, project);

				if (!database->Connect())
				{
					return nullptr;
				}

				// Only the first connection migrates. Running the update scripts from several
				// connections at once races on the history table.
				if (index == 0 && !database->ApplyMigrations())
				{
					return nullptr;
				}

				return database;
			},
			[](MySQLDatabase& database) { database.KeepAlive(); });

		if (!databasePool)
		{
			ELOG("Could not load the database");
			return 1;
		}

		ILOG("Database ready with " << databasePool->Size() << " connection(s)");

		const auto sync = [&ioService](std::function<void()> action) { ioService.post(std::move(action)); };

		// One adaptor per narrow interface. MySQLDatabase implements all of them, so each adaptor
		// is a static upcast performed on whichever pool thread the key routed to.
		const auto makeWorker = [&databasePool](auto interfaceTag)
		{
			using TInterface = typename decltype(interfaceTag)::type;
			return [&databasePool](uint64 key, std::function<void(TInterface&)> work)
			{
				databasePool->Dispatch(key, [work = std::move(work)](MySQLDatabase& database) { work(database); });
			};
		};

		AsyncDatabase asyncDatabase{ makeWorker(InterfaceTag<IDatabase>{}), sync };

		// Narrow async wrappers — each subsystem gets only the interface it needs.
		AsyncGuildDatabase  asyncGuildDb{ makeWorker(InterfaceTag<IGuildDatabase>{}), sync };
		AsyncGroupDatabase  asyncGroupDb{ makeWorker(InterfaceTag<IGroupDatabase>{}), sync };
		AsyncFriendDatabase asyncFriendDb{ makeWorker(InterfaceTag<IFriendDatabase>{}), sync };
		AsyncMOTDDatabase   asyncMotdDb{ makeWorker(InterfaceTag<IMOTDDatabase>{}), sync };
		AsyncChatChannelDatabase asyncChatChannelDb{ makeWorker(InterfaceTag<IChatChannelDatabase>{}), sync };
		AsyncPetDatabase    asyncPetDb{ makeWorker(InterfaceTag<IPetDatabase>{}), sync };
		AsyncCharacterAdminDatabase asyncCharacterAdminDb{ makeWorker(InterfaceTag<ICharacterAdminDatabase>{}), sync };
		AsyncAccountDeletionDatabase asyncAccountDeletionDb{ makeWorker(InterfaceTag<IAccountDeletionDatabase>{}), sync };
		AsyncTutorialDatabase asyncTutorialDb{ makeWorker(InterfaceTag<ITutorialDatabase>{}), sync };

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Create the world service
		/////////////////////////////////////////////////////////////////////////////////////////////////
		
		// Carries messages between the services and the sessions. Declared before all of them, because they
		// register their handlers here and send until the end.
		MessageBus messageBus{ sync, [&timerQueue]() { return timerQueue.GetNow(); }, false };
		DirectoryService directoryService{ messageBus };

		// Clients are verified by the login server, which is told how many players there are.
		std::unique_ptr<GateService> gateService;
		const auto loginConnector = std::make_shared<LoginConnector>(ioService, timerQueue, [&gateService]() { return gateService->GetPlayerCount(); });
		gateService = std::make_unique<GateService>(messageBus, *loginConnector);
		gateService->AddWorker(messageBus.GetWorker().GetWorker(), "");
		const scoped_connection accountKicked{ loginConnector->accountKicked.connect([&gateService](const uint64 account, const std::optional<auth::SessionKickReason> reason)
		{
			gateService->OnAccountKicked(account, reason);
		}) };

		// The work of one key runs in order, so an empty request is done when everything before it is.
		const AfterWrites afterWrites = [&asyncDatabase](const uint64 key, std::function<void()> done)
		{
			asyncDatabase.asyncRequestKeyed<void>(key, [](auto&&) {}, [done = std::move(done)](bool) { done(); });
		};

		RealmState realmState{ []() { return GetSystemTimeOfDay(); }, [&timerQueue]() { return timerQueue.GetNow(); } };
		PlayerManager playerManager{ config.maxPlayers, realmState, messageBus, afterWrites };
		playerManager.SetRealmName(config.realmName);

		messageBus.Answer<DeliverWhisper>(messageBus.GetWorker(), [&playerManager](Endpoint, const DeliverWhisper& whisper, const std::function<void(WhisperDelivered)>& answer)
		{
			Player* const player = playerManager.GetPlayerByCharacterGuid(whisper.recipient);
			if (player)
			{
				player->SendWhisperPacket(whisper.sender, ChatType::Whisper, whisper.text);
			}
			answer({ player != nullptr });
		});

		messageBus.Handle<MailArrived>(messageBus.GetWorker(), [&playerManager](Endpoint, const MailArrived& message)
		{
			if (Player* player = playerManager.GetPlayerByCharacterGuid(message.character))
			{
				player->SendMailNotify();
			}
		});

		// Initialize asset registry
		AssetRegistry::Initialize(config.dataFolder, {});

		const auto getNow = [&timerQueue]() { return timerQueue.GetNow(); };

		// World nodes connect here, to the hub and to the worker.
		std::unique_ptr<LinkPort> linkPort;
		try
		{
			linkPort = std::make_unique<LinkPort>(ioService, getNow, config.worldPort, *bindAddress);
		}
		catch (const mmo::BindFailedException&)
		{
			ELOG("Could not bind on tcp port " << config.worldPort << "! Maybe there is another server instance running on this port?");
			return 1;
		}

		NodeServer nodeServer{ messageBus, *linkPort,
			[&asyncDatabase](LinkKind, const String& name, std::function<void(std::optional<LinkCredentials>)> found)
			{
				asyncDatabase.asyncRequest([found = std::move(found)](const std::optional<WorldAuthData>& data)
				{
					found(data ? std::make_optional(LinkCredentials{ data->id, data->name, data->s, data->v }) : std::nullopt);
				}, &IDatabase::GetWorldAuthData, name);
			},
			getNow, config.maxWorlds };
		if (!nodeServer.IsUsable())
		{
			ELOG("No secure random numbers available, world nodes could not log in");
			return 1;
		}

		WorldManager worldManager{ messageBus, afterWrites };
		CharacterAdministration characterAdministration{ messageBus, worldManager.GetCharacterClaims(), asyncCharacterAdminDb };

		// Scheduled shutdowns count down on the timer queue, which the shutdown handler stops.
		OperationsService operationsService{ messageBus, asyncMotdDb, nodeServer,
			[&timerQueue]() { return timerQueue.GetNow(); },
			[&timerQueue](std::function<void()> callback, const GameTime time) { timerQueue.AddEvent(std::move(callback), time); } };

		// The pet module is added to the other modules below; world nodes report pet data to it.
		auto petModuleOwner = std::make_unique<PetModule>(asyncPetDb);
		PetModule& petModule = *petModuleOwner;

		// Keeps the io_service alive while the realm has no outstanding io of its own. Held by
		// pointer so the shutdown handler can release it -- a stack object could not be.
		auto ioWork = std::make_shared<asio::io_context::work>(ioService);

		FriendService friendService{ messageBus, asyncFriendDb };

		// Places every character in a shard of its map, on one of the world nodes. Has to exist before the guilds and
		// groups are loaded, which it hears about.
		PlacementService placementService{ messageBus, config.shards, nodeServer,
			[&project](const MapId mapId)
			{
				const proto::MapEntry* const map = project.maps.getById(mapId);
				return map && map->instancetype() != proto::MapEntry_MapInstanceType_GLOBAL;
			},
			[&timerQueue]() { return timerQueue.GetNow(); } };
		ShardService& shardService = placementService.GetShards();

		// Before anything lets the io service run, so that no node is missed.
		nodeServer.loggedIn.connect([&operationsService, &asyncDatabase](const LinkMember& node)
		{
			ILOG("World node " << node.credentials.name << " logged in from " << node.remoteAddress);
			operationsService.OnNodeReady(node.number);
			asyncDatabase.asyncRequestKeyed<void>(node.credentials.id,
				[id = node.credentials.id, address = node.remoteAddress, sessionKey = node.sessionKey.asHexStr(), build = node.build](auto&& database)
				{
					database->WorldLogin(id, sessionKey, address, build);
				},
				[name = node.credentials.name](const bool success)
				{
					if (!success)
					{
						WLOG("The login of world node " << name << " could not be recorded");
					}
				});
		});
		nodeServer.hostingChanged.connect([&shardService](const NodeId node, const std::vector<MapId>& maps, const uint32 capacity) { shardService.OnNodeChanged(node, maps, capacity); });
		nodeServer.instanceCountChanged.connect([&shardService](const NodeId node, const uint32 count) { shardService.OnInstanceCountChanged(node, count); });
		nodeServer.shardOpened.connect([&shardService](const InstanceId& id) { shardService.OnShardOpened(id); });
		nodeServer.shardClosed.connect([&shardService](const InstanceId& id) { shardService.OnShardClosed(id); });
		nodeServer.shardFailed.connect([&shardService](const InstanceId& id) { shardService.OnShardFailed(id); });
		nodeServer.lost.connect([&shardService](const NodeId node) { shardService.OnNodeLost(node); });

		// The side of the worker.
		NodeLinks nodeLinks{ messageBus, *linkPort, getNow,
			[&worldManager, &playerManager, &asyncDatabase, &project, &timerQueue, &petModule](const NodeKnown& node, LinkSession& link)
			{
				auto world = std::make_shared<World>(node, link, timerQueue, worldManager, playerManager, asyncDatabase, project, petModule);
				worldManager.AddWorld(world);
				return world;
			} };

		// Without an address: nodes reach it where they reach the hub.
		nodeServer.AddWorker(messageBus.GetWorker().GetWorker(), "", 0);

		std::function<void()> updateLinks;
		updateLinks = [&updateLinks, &linkPort, &nodeServer, &nodeLinks, &timerQueue]()
		{
			linkPort->Update();
			nodeServer.Update();
			nodeLinks.Update();
			timerQueue.AddEvent([&updateLinks]() { updateLinks(); }, timerQueue.GetNow() + constants::OneSecond / 4);
		};
		updateLinks();

		GuildService guildService{ messageBus, asyncGuildDb };
		guildService.Load();

		// Gameplay modules. Each owns its client packet handlers and reacts to player sessions;
		// see modules/realm_module.h for adding one.
		GroupSessions groupSessions;
		FollowLinks followLinks;
		RealmModules modules;
		modules.Add(std::make_unique<OperationsModule>(messageBus, playerManager, realmState));
		modules.Add(std::make_unique<BugReportModule>());
		modules.Add(std::make_unique<FriendModule>(messageBus, playerManager));
		modules.Add(std::make_unique<GuildModule>(messageBus, playerManager));
		modules.Add(std::make_unique<GroupModule>(messageBus, playerManager, groupSessions));
		modules.Add(std::make_unique<ObserverModule>(messageBus, playerManager, worldManager, asyncDatabase, followLinks));
		modules.Add(std::move(petModuleOwner));
		modules.Add(std::make_unique<TutorialModule>(asyncTutorialDb, playerManager));
		modules.Add(std::make_unique<ChannelModule>(messageBus, playerManager));
		modules.Add(std::make_unique<PlacementModule>(messageBus, playerManager, worldManager, groupSessions, project));

		messageBus.Subscribe<CharacterDeleted>(messageBus.GetWorker(), [&modules](const CharacterDeleted& event) { modules.OnCharacterDeleted(event.character); });

		std::vector<ChannelDefinition> channelDefinitions;
		for (const auto& entry : project.chatChannels.getTemplates().entry())
		{
			channelDefinitions.push_back({ entry.id(), entry.name(), entry.has_flags() ? entry.flags() : 0 });
		}
		ILOG("Loaded " << channelDefinitions.size() << " chat channel(s)");
		ChannelService channelService{ messageBus, asyncChatChannelDb, channelDefinitions, config.channelRoomSize };

		// Channels are not real time: what is written is collected and delivered together.
		constexpr GameTime channelFlushInterval = 1500;
		std::function<void()> flushChannels;
		flushChannels = [&flushChannels, &channelService, &timerQueue]()
		{
			channelService.Flush();
			timerQueue.AddEvent([&flushChannels]() { flushChannels(); }, timerQueue.GetNow() + channelFlushInterval);
		};
		flushChannels();

		// Wait for all guilds to load.
		//
		// Only the io service is pumped now: the query itself runs on a pool thread, and its
		// result comes back through the sync dispatcher, which posts here. run_one() blocks until
		// that arrives rather than spinning.
		while (!guildService.IsLoaded())
		{
			ioService.run_one();
		}

		GroupService groupService{ messageBus, asyncGroupDb };
		groupService.Load();
		while (!groupService.IsLoaded())
		{
			ioService.run_one();
		}

		const scoped_connection retiredNodes{ shardService.nodeEmpty.connect([&nodeServer](const NodeId node) { nodeServer.StopNode(node); }) };

		// What the admin panel shows. Costs nothing unless somebody asks for it.
		ClusterReport clusterReport{ messageBus,
			[&nodeServer](const NodeId node)
			{
				const std::optional<NodeServer::Description> description = nodeServer.Find(node);
				return description ? ClusterNode{ description->name, description->isDirect } : ClusterNode{};
			},
			[&project](const uint32 mapId)
			{
				const proto::MapEntry* map = project.maps.getById(mapId);
				return map ? ClusterMap{ map->name(), map->instancetype() != proto::MapEntry_MapInstanceType_GLOBAL } : ClusterMap{};
			},
			[&timerQueue]() { return timerQueue.GetNow(); } };
		if (const auto worlds = databasePool->Primary().ListWorlds())
		{
			for (const WorldListEntry& world : *worlds)
			{
				clusterReport.AddRegisteredNode(world.name);
			}
		}

		AccountDeletionService accountDeletions{ messageBus, asyncAccountDeletionDb,
			[&loginConnector](const auth::AccountDeletionPosition& last) { return loginConnector->RequestAccountDeletions(last); } };

		// Stops with the timer queue at shutdown.
		std::function<void()> updateShards;
		updateShards = [&updateShards, &placementService, &groupService, &accountDeletions, &timerQueue, &messageBus, &playerManager]()
		{
			messageBus.Update();
			playerManager.ReportLoad("", 0);
			accountDeletions.Update(timerQueue.GetNow());
			groupService.Update(timerQueue.GetNow());
			placementService.Update();
			timerQueue.AddEvent([&updateShards]() { updateShards(); }, timerQueue.GetNow() + constants::OneSecond);
		};
		updateShards();

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Login at login server
		/////////////////////////////////////////////////////////////////////////////////////////////////

		const scoped_connection deletionsAvailable{ loginConnector->deletionsAvailable.connect([&accountDeletions]() { accountDeletions.OnAvailable(); }) };
		const scoped_connection deletionsReceived{ loginConnector->deletionsReceived.connect([&accountDeletions](const auth::AccountDeletionBatch& batch) { accountDeletions.OnReceived(batch); }) };
		if (!loginConnector->Login(config.loginServerAddress, config.loginServerPort, config.realmName, config.realmPasswordHash))
		{
			return 1;
		}

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Create the player service
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Create the player server
		std::unique_ptr<game::Server> playerServer;
		try
		{
			playerServer.reset(new mmo::game::Server(std::ref(ioService), config.playerPort, std::bind(&mmo::game::Connection::Create, std::ref(ioService), nullptr), *bindAddress));
		}
		catch (const mmo::BindFailedException &)
		{
			ELOG("Could not bind on tcp port " << config.playerPort << "! Maybe there is another server instance running on this port?");
			return 1;
		}

		// Careful: Called by multiple threads!
		const auto createPlayer = [&playerManager, &worldManager, &asyncDatabase, &project, &timerQueue, &modules, &config, &messageBus, &groupSessions, &followLinks](std::shared_ptr<Player::Client> connection)
		{
			asio::ip::address address;

			try
			{
				address = connection->getRemoteAddress();
			}
			catch (const asio::system_error &error)
			{
				ELOG(error.what());
				return;
			}

			if (playerManager.HasPlayerCapacityBeenReached())
			{
				WLOG("Rejecting player connection from " << address << ": the configured capacity of "
					<< config.maxPlayers << " has been reached");
				connection->close();
				return;
			}

			if (!playerManager.CanAcceptFrom(address))
			{
				WLOG("Too many connections without a login, refusing a client from " << address);
				connection->close();
				return;
			}

			// See the login server: the largest client->realm packet is a chat message, so
			// 64 KiB is generous. Server<->server links keep the 16 MiB default.
			connection->SetMaxReceiveBufferSize(64 * 1024);

			auto player = std::make_shared<Player>(timerQueue, playerManager, worldManager, asyncDatabase, connection, address.to_string(), project, modules, messageBus, groupSessions, followLinks);
			ILOG("Incoming player connection from " << address);
			playerManager.AddPlayer(std::move(player));

			// Now we can start receiving data
			connection->startReceiving();
		};

		// Closes connections that never sign in or do not read
		Countdown connectionCheckCountdown(timerQueue);
		const scoped_connection connectionCheck{ connectionCheckCountdown.ended.connect([&playerManager, &connectionCheckCountdown]()
		{
			playerManager.CheckConnections(GetAsyncTimeMs());
			connectionCheckCountdown.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 5);
		}) };
		connectionCheckCountdown.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 5);

		// Start accepting incoming player connections
		const scoped_connection playerConnected{ playerServer->connected().connect(createPlayer) };
		playerServer->startAccept();

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Create the web service
		/////////////////////////////////////////////////////////////////////////////////////////////////

		auto webService = std::make_unique<WebService>(
			ioService,
			config.webPort,
			*bindAddress,
			config.webPassword,
			// Slot 0. The REST handlers call this synchronously on the io thread while a pool
			// thread uses the same instance; both take m_databaseMutex, exactly as the io thread
			// and the db thread did before.
			databasePool->Primary(),
			messageBus,
			nodeServer,
			clusterReport,
			project
		);

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Graceful shutdown
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Declared before the handler that captures it, so the handler can cancel its own wait.
		std::unique_ptr<asio::signal_set> shutdownSignals;
		// Shared by the signal handler and the scheduled shutdown below, and safe to call twice:
		// a SIGTERM arriving while a scheduled shutdown is winding down must not stop things again.
		bool realmStopped = false;
		const std::function<void()> stopRealm = [&linkPort, &nodeServer, &nodeLinks, &playerServer, &webService, &playerManager,
			 &shutdownSignals, &timerQueue, &ioWork, &databasePool, &realmStopped, &loginConnector, &messageBus]()
		{
			if (realmStopped)
			{
				return;
			}
			realmStopped = true;

			ILOG("Stopping the realm server cleanly");

			// Stop taking new work first, so nothing arrives while the rest winds down. The web
			// service counts: its acceptor holds a pending async_accept that would otherwise keep
			// the io_service busy forever.
			playerServer->Stop();
			linkPort->Stop();
			if (webService)
			{
				webService->Stop();
			}

			// An armed timer is outstanding io_service work, so the queue has to be stopped or
			// the service never runs dry.
			timerQueue.Stop();

			// Then close what is already connected.
			playerManager.DisconnectAll();

			// World nodes learn that it is on purpose, and look for the next realm process.
			nodeLinks.Stop();
			nodeServer.Stop();

			// Nobody is left who could do something with a message.
			messageBus.Stop();

			// The link to the login server is an open socket with a pending read, so it is outstanding
			// io work like any other. tools/shutdown_check.py cannot see it: it runs the realm without
			// a login server, so the connector is never connected there.
			loginConnector->Shutdown();

			// The pending async_wait on the signal set is itself outstanding io_service work.
			// Left armed, the service would never run dry and ioService.run() would never return.
			if (shutdownSignals)
			{
				asio::error_code error;
				shutdownSignals->cancel(error);
			}

			// Releasing the work guard is what lets the service drain and run() return. Note this
			// is the ONLY thing that winds it down: ioService.stop() would discard the closes
			// above instead of running them.
			ioWork.reset();

			// Stopped last, so nothing can still be queueing database work. The pool drains
			// rather than discards: what is queued at this point is character writes.
			if (databasePool)
			{
				databasePool->Stop();
			}
		};
		// SIGTERM (docker stop) and Ctrl+C run the same sequence as a scheduled shutdown, just without
		// the countdown. Calling stopRealm directly here would close the world links in the same step
		// as the player kicks, and the character data the world nodes send back would have nowhere to
		// go. If a scheduled shutdown is already winding down, that one finishes.
		shutdownSignals = InstallShutdownHandler(ioService, [&operationsService]()
		{
			ILOG("Shutdown signal received - saving characters before stopping");
			operationsService.StopNow();
		});

		// The shutdown sequence, which the operations service leads: log the players out first (their logout saves travel world -> realm
		// on the same links), then tell the world nodes to go, and stop the realm once they have
		// disconnected or the grace period ran out. The database pool keeps running until then, so
		// the character data the world nodes send back is still written, and stopRealm drains it.
		const GameTime worldGracePeriod = constants::OneSecond * 15;
		const GameTime worldPollInterval = constants::OneSecond / 4;
		std::function<void(GameTime)> stopOnceWorldsAreGone;
		stopOnceWorldsAreGone = [&stopOnceWorldsAreGone, &nodeServer, &nodeLinks, &timerQueue, &ioService, &stopRealm](const GameTime deadline)
		{
			const size_t remaining = std::max(nodeServer.GetCount(), nodeLinks.GetCount());
			if (remaining == 0 || timerQueue.GetNow() >= deadline)
			{
				if (remaining != 0)
				{
					WLOG(remaining << " world node(s) did not disconnect in time - stopping anyway");
				}

				// Posted rather than run here: this is a timer queue callback, and stopping
				// stops that queue.
				ioService.post([&stopRealm]() { stopRealm(); });
				return;
			}

			timerQueue.AddEvent([&stopOnceWorldsAreGone, deadline]() { stopOnceWorldsAreGone(deadline); }, timerQueue.GetNow() + worldPollInterval);
		};

		const scoped_connection stopping{ operationsService.stopping.connect([&playerServer, &loginConnector]()
		{
			playerServer->Stop();

			// Leaving the login server takes the realm off the realm list right away, instead of
			// listing it until the very end while its player port no longer accepts anyone. Nothing
			// still needs the link: it only verifies new client sessions.
			loginConnector->Shutdown();
		}) };
		const scoped_connection nodesStopped{ operationsService.nodesStopped.connect([&timerQueue, &stopOnceWorldsAreGone, worldGracePeriod]()
		{
			stopOnceWorldsAreGone(timerQueue.GetNow() + worldGracePeriod);
		}) };

		/////////////////////////////////////////////////////////////////////////////////////////////////
		// Launch worker threads
		/////////////////////////////////////////////////////////////////////////////////////////////////

		// Single-threaded on purpose. Cross-session access throughout this server (player groups
		// and others) goes through raw Player pointers taken from the
		// managers, which is only sound while one thread runs all of it. See the threading note
		// on PlayerManager before changing this.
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

		// Already stopped by the shutdown handler on the signal path; Stop() is idempotent and
		// this covers the paths that exit without a signal.
		databasePool->Stop();

		ILOG("Realm server stopped cleanly");

		return 0;
	}
}

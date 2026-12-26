// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub.h"

#include "configuration.h"
#include "mysql_database.h"
#include "web_service.h"

#include "log/default_log_levels.h"
#include "proto_data/project.h"

#include <ctime>

namespace mmo
{
	namespace
	{
		/// How long nodes may take to save and leave at a shutdown.
		constexpr GameTime ShutdownLimit = constants::OneSecond * 15;

		std::vector<ChannelDefinition> GetChannelDefinitions(const proto::Project& project)
		{
			std::vector<ChannelDefinition> definitions;
			for (const auto& entry : project.chatChannels.getTemplates().entry())
			{
				definitions.push_back({ entry.id(), entry.name(), entry.has_flags() ? entry.flags() : 0 });
			}
			ILOG("Loaded " << definitions.size() << " chat channel(s)");
			return definitions;
		}

		bool IsDungeon(const proto::Project& project, const MapId mapId)
		{
			const proto::MapEntry* const map = project.maps.getById(mapId);
			return map && map->instancetype() != proto::MapEntry_MapInstanceType_GLOBAL;
		}
	}

	Hub::Hub(const RealmContext& context, RealmDatabases& databases, HubRecords& records)
		: m_context(context)
		, m_databases(databases)
		, m_records(records)
		, m_gathering(records.GetLastState().members, [&timers = context.timers]() { return timers.GetNow(); })
		, m_loginConnector(std::make_shared<LoginConnector>(context.io, context.timers, [this]() { return m_gate.GetPlayerCount(); }))
		, m_directory(context.bus, [&databases](const uint64 character, const uint64 played, std::function<void(std::optional<uint64>)> raised)
			{
				const auto failed = [raised]() { raised(std::nullopt); };
				databases.realm.asyncRequestKeyedOrFail(character, std::move(raised), failed, &IDatabase::RaiseSessionNumber, character, played);
			},
			[&databases](const uint64 character, std::function<void(std::optional<NodeId>)> found)
			{
				const auto failed = [found]() { found(std::nullopt); };
				databases.realm.asyncRequestKeyedOrFail(character, std::move(found), failed, &IDatabase::GetSessionNode, character);
			})
		, m_gate(context.bus, *m_loginConnector, [this](const WorkerId worker) { return !m_hubServer || m_hubServer->IsConnected(worker); })
		, m_nodeServer(context.bus, context.port,
			[&databases](LinkKind, const String& name, std::function<void(std::optional<LinkCredentials>)> found)
			{
				databases.realm.asyncRequest([found = std::move(found)](const std::optional<WorldAuthData>& data)
				{
					found(data ? std::make_optional(LinkCredentials{ data->id, data->name, data->s, data->v }) : std::nullopt);
				}, &IDatabase::GetWorldAuthData, name);
			},
			[&timers = context.timers]() { return timers.GetNow(); }, context.config.maxWorlds, &game::GenerateNonce,
			MemberNumbers{ records.GetNextNumber(LinkKind::Node), [this](const String& name, const uint64 number) { return m_gathering.IsAwaited(LinkKind::Node, name, number); } },
			records.GetFirstLink())
		, m_operations(context.bus, databases.motd, m_nodeServer, context.config.realmName, records,
			[&timers = context.timers]() { return timers.GetNow(); },
			[&timers = context.timers](std::function<void()> callback, const GameTime time) { timers.AddEvent(std::move(callback), time); })
		, m_friends(context.bus, databases.friends)
		, m_placement(context.bus, databases.dungeons, context.config.shards, m_nodeServer,
			[&project = context.project](const MapId mapId) { return IsDungeon(project, mapId); },
			[&timers = context.timers]() { return timers.GetNow(); })
		, m_guilds(context.bus, databases.guilds)
		, m_channels(context.bus, databases.channels, GetChannelDefinitions(context.project), context.config.channelRoomSize)
		, m_groups(context.bus, databases.groups)
		, m_clusterReport(context.bus,
			[this](const NodeId node)
			{
				const std::optional<NodeServer::Description> description = m_nodeServer.Find(node);
				return description ? ClusterNode{ description->name, description->isDirect } : ClusterNode{};
			},
			[&project = context.project](const uint32 mapId)
			{
				const proto::MapEntry* const map = project.maps.getById(mapId);
				return map ? ClusterMap{ map->name(), IsDungeon(project, mapId) } : ClusterMap{};
			},
			[&timers = context.timers]() { return timers.GetNow(); })
		, m_accountDeletions(context.bus, databases.accountDeletions,
			[this](const auth::AccountDeletionPosition& last) { return m_loginConnector->RequestAccountDeletions(last); })
	{
		m_connections += m_loginConnector->accountKicked.connect([this](const uint64 account, const std::optional<auth::SessionKickReason> reason) { m_gate.OnAccountKicked(account, reason); });
		m_connections += m_loginConnector->deletionsAvailable.connect([this]() { m_accountDeletions.OnAvailable(); });
		m_connections += m_loginConnector->deletionsReceived.connect([this](const auth::AccountDeletionBatch& batch) { m_accountDeletions.OnReceived(batch); });

		// Leaving the login server takes the realm off the realm list right away, instead of listing it until the very end
		// while nobody accepts players any more. Nothing still needs the link: it only verifies new client sessions.
		m_connections += m_operations.stopping.connect([this]() { m_loginConnector->Shutdown(); });
		m_connections += m_operations.nodesStopped.connect([this]() { FinishOnceEmpty(m_context.timers.GetNow() + ShutdownLimit); });

		m_nodeServer.Gather();
		m_directory.GetClaims().Gather();
		m_placement.Gather(records.GetFirstLink());

		// Before anything lets the io service run, so that no node is missed.
		ConnectNodes();
		m_connections += m_gathering.workerMissing.connect([this](const WorkerId worker)
		{
			if (m_hubServer && m_hubServer->Has(worker))
			{
				// It is here, but has not told what it has.
				m_hubServer->Remove(worker);
				return;
			}
			OnWorkerGone(worker);
		});
		context.bus.Handle<WorkerReported>(Endpoint::Service(ServiceId::Gate), [this](const Endpoint sender, const WorkerReported&)
		{
			ILOG("Worker " << sender.GetWorker() << " has returned");

			// Its report has caused events that are still on their way to the services, which have to know them when they open.
			m_context.io.post([this, worker = sender.GetWorker()]() { m_gathering.OnReported(LinkKind::Worker, worker); });
		});
		m_connections += m_gathering.nodeMissing.connect([this](const NodeId node)
		{
			if (m_nodeServer.Find(node))
			{
				// It is here, but has not told what it has.
				m_nodeServer.Remove(node);
				return;
			}
			m_records.OnLost(LinkKind::Node, node);
			m_nodeServer.OnMissing(node);
			m_directory.GetClaims().OnNodeLost(node);
			m_placement.GetShards().OnNodeLost(node);
		});
		m_connections += m_gathering.opened.connect([this]()
		{
			ILOG("The services are open");
			const std::vector<NodeId> awaited = m_gathering.GetAwaitedNodes();
			m_nodeServer.Open(awaited);
			m_directory.GetClaims().Open(awaited);
			m_friends.OnServicesOpen();
			m_groups.OnServicesOpen(m_context.timers.GetNow());
			m_guilds.OnServicesOpen();
			if (m_operations.IsShutdownPending())
			{
				m_placement.GetShards().SetMergingPaused(true);
			}
			m_placement.Open(awaited);
			if (m_hubServer)
			{
				m_hubServer->Open();
			}
		});

		m_linkTimer.emplace(context.timers, constants::OneSecond / 4, [this]()
		{
			m_nodeServer.Update();
			if (m_hubServer)
			{
				m_hubServer->Update();
			}
			m_gathering.Update();
		});
		m_serviceTimer.emplace(context.timers, constants::OneSecond, [this]()
		{
			m_directory.GetClaims().Update();
			if (!m_gathering.IsOpen())
			{
				return;
			}

			m_accountDeletions.Update(m_context.timers.GetNow());
			m_groups.Update(m_context.timers.GetNow());
			m_placement.Update();
			m_gate.Update();
		});

		// Channels are not real time: what is written is collected and delivered together.
		m_channelTimer.emplace(context.timers, 1500, [this]() { m_channels.Flush(); });
	}

	Hub::~Hub() = default;

	void Hub::ConnectNodes()
	{
		ShardService& shards = m_placement.GetShards();
		const auto onReady = [this](const LinkMember& node)
		{
			ILOG("World node " << node.credentials.name << " logged in from " << node.remoteAddress);
			m_operations.OnNodeReady(node.number);
			m_databases.realm.asyncRequestKeyed<void>(node.credentials.id,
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
		};
		m_connections += m_nodeServer.loggedIn.connect([this, onReady](const LinkMember& node)
		{
			m_records.OnJoined({ LinkKind::Node, node.number, node.credentials.name });
			m_gathering.OnJoined(LinkKind::Node, node.credentials.name);
			onReady(node);
		});
		m_connections += m_nodeServer.returned.connect(onReady);
		m_connections += m_nodeServer.reported.connect([this](const NodeId node)
		{
			m_directory.GetClaims().OnNodeReturned(node);
			m_placement.GetShards().OnNodeReturned(node);
			m_gathering.OnReported(LinkKind::Node, node);
		});
		m_connections += m_nodeServer.instanceReturned.connect([this, &shards](const NodeId node, const InstanceId& id, const MapId map)
		{
			shards.OnShardReturned(node, id, map, IsDungeon(m_context.project, map));
		});
		m_connections += m_nodeServer.hostingChanged.connect([&shards](const NodeId node, const std::vector<MapId>& maps, const uint32 capacity) { shards.OnNodeChanged(node, maps, capacity); });
		m_connections += m_nodeServer.instanceCountChanged.connect([&shards](const NodeId node, const uint32 count) { shards.OnInstanceCountChanged(node, count); });
		m_connections += m_nodeServer.shardOpened.connect([&shards](const InstanceId& id) { shards.OnShardOpened(id); });
		m_connections += m_nodeServer.shardClosed.connect([&shards](const InstanceId& id) { shards.OnShardClosed(id); });
		m_connections += m_nodeServer.shardFailed.connect([&shards](const InstanceId& id) { shards.OnShardFailed(id); });
		m_connections += m_nodeServer.lost.connect([this, &shards](const NodeId node)
		{
			m_records.OnLost(LinkKind::Node, node);
			shards.OnNodeLost(node);
			m_gathering.OnReported(LinkKind::Node, node);
		});

		// What the nodes keep for lost workers.
		CharacterRegistry& claims = m_directory.GetClaims();
		m_connections += m_nodeServer.linked.connect([&claims](const NodeId node, const WorkerId worker, const uint64 link) { claims.OnNodeLinked(node, worker, link); });
		m_connections += m_nodeServer.linkReported.connect([&claims](const NodeId node, const WorkerLinkReport& report) { claims.OnWorkerLinkLost(node, report); });
		m_connections += m_nodeServer.keptWritten.connect([&claims](const NodeId node, const KeptStay& kept) { claims.OnKeptWritten(node, kept); });
		m_connections += m_nodeServer.lost.connect([&claims](const NodeId node) { claims.OnNodeLost(node); });
		m_connections += m_nodeServer.characterLeft.connect([&claims](const NodeId node, const WorkerId worker, const uint64 link, const KeptStay& stay) { claims.OnNodeCharacter(worker, { node, link }, stay); });
		m_connections += m_nodeServer.keptReturned.connect([&claims](const NodeId node, const KeptStay& kept) { claims.OnKeptReturned(node, kept); });
		m_connections += claims.writeKept.connect([this](const NodeId node, const KeptStay& kept, const uint64 session) { m_nodeServer.WriteKept(node, kept, session); });
		m_connections += claims.forgetKept.connect([this](const NodeId node, const KeptStay& kept) { m_nodeServer.ForgetKept(node, kept); });

		m_connections += shards.nodeEmpty.connect([this](const NodeId node) { m_nodeServer.StopNode(node); });
	}

	void Hub::AddOwnWorker(const WorkerId worker)
	{
		m_gate.AddWorker(worker, "");

		// Without an address: nodes reach it where they reach the hub.
		m_nodeServer.AddWorker(worker, "", 0);
	}

	bool Hub::Load()
	{
		// The queries run on a database thread and their results are posted here. run_one() blocks until something arrives.
		m_guilds.Load();
		while (!m_guilds.IsLoaded() && !m_context.isStopping)
		{
			m_context.io.run_one();
		}

		m_groups.Load();
		while (!m_groups.IsLoaded() && !m_context.isStopping)
		{
			m_context.io.run_one();
		}

		m_placement.Load();
		while (!m_placement.IsLoaded() && !m_context.isStopping)
		{
			m_context.io.run_one();
		}

		// Nobody sends a mail again that is older than a day.
		const uint64 yesterday = static_cast<uint64>(std::time(nullptr)) - 24 * 60 * 60;
		m_databases.mails.asyncRequest([](const bool success)
		{
			if (!success)
			{
				WLOG("Old mail drafts could not be deleted");
			}
		}, &IMailDatabase::DeleteOldMailDrafts, yesterday);
		return !m_context.isStopping;
	}

	bool Hub::OpenForWorkers()
	{
		m_hubServer = std::make_unique<HubServer>(m_context.bus, m_context.port,
			[this](LinkKind, const String& name, std::function<void(std::optional<LinkCredentials>)> found)
			{
				m_databases.workers.asyncRequest([found = std::move(found)](const std::optional<WorkerAuthData>& data)
				{
					found(data ? std::make_optional(LinkCredentials{ data->id, data->name, data->s, data->v }) : std::nullopt);
				}, &IWorkerDatabase::GetWorkerAuthData, name);
			},
			[&timers = m_context.timers]() { return timers.GetNow(); }, &game::GenerateNonce, 
			MemberNumbers{ m_records.GetNextNumber(LinkKind::Worker), [this](const String& name, const uint64 number) { return m_gathering.IsAwaited(LinkKind::Worker, name, number); } });
		if (!m_hubServer->IsUsable())
		{
			ELOG("No secure random numbers available, workers could not log in");
			return false;
		}

		// The login server sends players to the workers from the first login on.
		m_connections += m_gate.workersChanged.connect([this](const std::vector<auth::RealmWorker>& workers) { m_loginConnector->SendWorkers(workers); });
		m_connections += m_loginConnector->loggedIn.connect([this]() { m_gate.OnLoggedIn(); });

		m_connections += m_hubServer->workerJoined.connect([this](const LinkMember& worker)
		{
			const auto number = static_cast<WorkerId>(worker.number);
			ILOG("Worker " << worker.credentials.name << " logged in from " << worker.remoteAddress << " and is worker " << number);
			m_records.OnJoined({ LinkKind::Worker, number, worker.credentials.name });
			m_gathering.OnJoined(LinkKind::Worker, worker.credentials.name);
			m_gate.AddWorker(number, worker.credentials.name);
			m_nodeServer.AddWorker(number, worker.publicAddress, worker.publicPort);
		});
		m_connections += m_hubServer->workerAdopted.connect([this](const LinkMember& worker)
		{
			const auto number = static_cast<WorkerId>(worker.number);
			ILOG("Worker " << number << ", " << worker.credentials.name << ", is back from " << worker.remoteAddress);
			m_gate.AddWorker(number, worker.credentials.name);
			m_nodeServer.AddReturnedWorker(number, worker.publicAddress, worker.publicPort);
		});
		m_connections += m_hubServer->workerLost.connect([this](const WorkerId worker)
		{
			WLOG("Worker " << worker << " is gone");
			OnWorkerGone(worker);
			m_gathering.OnReported(LinkKind::Worker, worker);
		});
		return true;
	}

	void Hub::OnWorkerGone(const WorkerId worker)
	{
		m_records.OnLost(LinkKind::Worker, worker);
		m_gate.RemoveWorker(worker);
		m_nodeServer.RemoveWorker(worker);
		m_directory.RemoveWorker(worker);
	}

	bool Hub::Gather()
	{
		m_gathering.Start();
		while (!m_gathering.IsOpen() && !m_context.isStopping)
		{
			m_context.io.run_one();
		}
		return !m_context.isStopping;
	}

	bool Hub::Open()
	{
		if (const auto worlds = m_databases.GetPrimary().ListWorlds())
		{
			for (const WorldListEntry& world : *worlds)
			{
				m_clusterReport.AddRegisteredNode(world.name);
			}
		}

		const Configuration& config = m_context.config;
		if (!m_loginConnector->Login(config.loginServerAddress, config.loginServerPort, config.realmName, config.realmPasswordHash))
		{
			return false;
		}

		// Its handlers call the primary connection on the main thread while a database thread uses the same one. Both take
		// its mutex.
		m_webService = std::make_unique<WebService>(m_context.io, config.webPort, m_context.bindAddress, config.webPassword, m_databases.GetPrimary(),
			m_context.bus, m_nodeServer, m_clusterReport, m_context.project);

		// Later, because a shutdown may be due that ends the process: it has to be up for that.
		m_context.io.post([this]() { m_operations.Open(); });
		return true;
	}

	void Hub::StopNow()
	{
		m_operations.StopNow();
	}

	void Hub::FinishOnceEmpty(const GameTime deadline)
	{
		const size_t nodes = m_nodeServer.GetCount();
		const size_t workers = m_hubServer ? m_hubServer->GetCount() : 0;
		const bool isEmpty = nodes == 0 && workers == 0;
		if (isEmpty || m_context.timers.GetNow() >= deadline)
		{
			if (!isEmpty)
			{
				WLOG(nodes << " world node(s) and " << workers << " worker(s) did not disconnect in time - stopping anyway");
			}
			finished();
			return;
		}

		m_context.timers.AddEvent([this, deadline]() { FinishOnceEmpty(deadline); }, m_context.timers.GetNow() + constants::OneSecond / 4);
	}

	void Hub::Close(const bool isRealmOver)
	{
		// Its acceptor holds a pending async_accept that would otherwise keep the io service busy forever.
		if (m_webService)
		{
			m_webService->Stop();
		}

		m_nodeServer.Stop(isRealmOver);
		if (m_hubServer)
		{
			m_hubServer->Stop(isRealmOver);
		}

		// An open socket with a pending read is outstanding io work like any other. tools/shutdown_check.py cannot see it: it
		// runs the realm without a login server, so the connector is never connected there.
		m_loginConnector->Shutdown();
	}
}

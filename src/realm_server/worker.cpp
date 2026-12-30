// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "worker.h"

#include "configuration.h"
#include "messaging/message_bus.h"
#include "modules/bug_report_module.h"
#include "modules/channel_module.h"
#include "modules/friend_module.h"
#include "modules/group_module.h"
#include "modules/guild_module.h"
#include "modules/observer_module.h"
#include "modules/operations_module.h"
#include "modules/pet_module.h"
#include "modules/placement_module.h"
#include "modules/tutorial_module.h"
#include "services/directory/directory_messages.h"
#include "services/operations/operations_messages.h"
#include "sessions/player.h"
#include "sessions/world.h"

#include "game/time_of_day.h"
#include "base/utilities.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

namespace mmo
{
	namespace
	{
		/// How long the characters may take to be saved at a shutdown.
		constexpr GameTime SaveLimit = constants::OneSecond * 15;

		/// The work of one key runs in order, so an empty request is done when everything before it is.
		AfterWrites MakeAfterWrites(AsyncDatabase& database)
		{
			return [&database](const uint64 key, std::function<void()> done)
			{
				database.asyncRequestKeyed<void>(key, [](auto&&) {}, [done = std::move(done)](bool) { done(); });
			};
		}

		CharacterClaims::StoreNode MakeStoreNode(AsyncDatabase& database)
		{
			return [&database](const uint64 character, const uint64 session, const NodeId node)
			{
				database.asyncRequestKeyed<void>(character, [character, session, node](auto&& connection) { connection->SetSessionNode(character, session, node); }, [character](const bool success)
				{
					if (!success)
					{
						WLOG("The world node of character " << log_hex_digit(character) << " could not be stored");
					}
				});
			};
		}

		RealmBagHandover::FindHolder MakeFindHolder(AsyncDatabase& database)
		{
			return [&database](const uint64 account, std::function<void(std::optional<uint64>)> found)
			{
				const auto failed = [found]() { found(std::nullopt); };
				database.asyncRequestKeyedOrFail(account, std::move(found), failed, &IDatabase::GetRealmBagHolder, account);
			};
		}

		RealmBagHandover::ChangeHolder MakeChangeHolder(AsyncDatabase& database)
		{
			return [&database](const uint64 account, const uint64 previous, const uint64 session, const uint64 next, std::function<void(std::optional<uint64>)> changed)
			{
				const auto failed = [changed]() { changed(std::nullopt); };
				database.asyncRequestKeyedOrFail(account, std::move(changed), failed, &IDatabase::ChangeRealmBagHolder, account, previous, session, next);
			};
		}
	}

	Worker::Worker(const RealmContext& context, RealmDatabases& databases)
		: m_context(context)
		, m_databases(databases)
		, m_realmState([]() { return GetSystemTimeOfDay(); }, [&timers = context.timers]() { return timers.GetNow(); })
		, m_playerManager(context.config.maxPlayers, m_realmState, context.bus, MakeAfterWrites(databases.realm))
		, m_worldManager(context.bus, MakeAfterWrites(databases.realm), MakeStoreNode(databases.realm))
		, m_realmBagHandover(m_worldManager.GetCharacterClaims(), MakeFindHolder(databases.realm), MakeChangeHolder(databases.realm))
		, m_characterAdministration(context.bus, m_worldManager.GetCharacterClaims(), databases.characterAdministration)
		, m_characterWriter(databases.characterSaves, context.project, context.timers)
		, m_keptSavesWriter(m_characterWriter, databases.pets, databases.mails, [this](const uint64 character) { m_playerManager.NotifyMail(character); })
		, m_nodeLinks(context.bus, context.port, [&timers = context.timers]() { return timers.GetNow(); },
			[this](const NodeKnown& node, LinkSession& link)
			{
				auto world = std::make_shared<World>(node, link, m_worldManager, m_playerManager, m_databases.realm, m_characterWriter, m_keptSavesWriter, *m_petModule);
				m_worldManager.AddWorld(world);
				return world;
			})
		, m_hubWait(context.bus, [&timers = context.timers]() { return timers.GetNow(); })
		, m_connectionCheck(context.timers)
	{
		AnswerWorkers();

		MessageBus& bus = context.bus;
		const Endpoint self = bus.GetWorker();

		// Each module owns its client packet handlers and reacts to sessions; see modules/realm_module.h for adding one.
		auto petModule = std::make_unique<PetModule>(databases.pets);
		m_petModule = petModule.get();
		m_modules.Add(std::make_unique<OperationsModule>(bus, m_playerManager, m_realmState));
		m_modules.Add(std::make_unique<BugReportModule>());
		m_modules.Add(std::make_unique<FriendModule>(bus, m_playerManager));
		m_modules.Add(std::make_unique<GuildModule>(bus, m_playerManager));
		m_modules.Add(std::make_unique<GroupModule>(bus, m_playerManager, m_groupSessions));
		m_modules.Add(std::make_unique<ObserverModule>(bus, m_playerManager, m_worldManager, databases.realm, m_followLinks));
		m_modules.Add(std::move(petModule));
		m_modules.Add(std::make_unique<TutorialModule>(databases.tutorial, m_playerManager));
		m_modules.Add(std::make_unique<ChannelModule>(bus, m_playerManager));
		m_modules.Add(std::make_unique<PlacementModule>(bus, m_playerManager, m_worldManager, m_groupSessions, context.project));
		bus.Subscribe<CharacterDeleted>(self, [this](const CharacterDeleted& event) { m_modules.OnCharacterDeleted(event.character); });

		// The realm ends: the saves of the logout travel over the links to the nodes, which are told to end afterwards.
		bus.Answer<StopSessions>(self, [this](Endpoint, const StopSessions&, const std::function<void(SessionsStopped)>& answer)
		{
			LogOutAll();
			answer({});
			FinishOnce([this]() { return m_nodeLinks.GetCount() == 0; });
		});

		m_linkTimer.emplace(context.timers, constants::OneSecond / 4, [this]()
		{
			m_nodeLinks.Update();
			CheckFinished();
		});
		// Closes connections that never sign in or do not read
		m_connections += m_connectionCheck.ended.connect([this]()
		{
			m_playerManager.CheckConnections(GetAsyncTimeMs());
			m_connectionCheck.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 5);
		});
		m_connectionCheck.SetEnd(GetAsyncTimeMs() + constants::OneSecond * 5);
	}

	Worker::~Worker() = default;

	void Worker::AnswerWorkers()
	{
		MessageBus& bus = m_context.bus;
		bus.Answer<DeliverWhisper>(bus.GetWorker(), [this](Endpoint, const DeliverWhisper& whisper, const std::function<void(WhisperDelivered)>& answer)
		{
			Player* const player = m_playerManager.GetPlayerByCharacterGuid(whisper.recipient);
			if (player)
			{
				player->SendWhisperPacket(whisper.sender, ChatType::Whisper, whisper.text);
			}
			answer({ player != nullptr });
		});
		bus.Handle<MailArrived>(bus.GetWorker(), [this](Endpoint, const MailArrived& message)
		{
			if (Player* const player = m_playerManager.GetPlayerByCharacterGuid(message.character))
			{
				player->SendMailNotify();
			}
		});
	}

	bool Worker::Open()
	{
		try
		{
			m_playerServer = std::make_unique<game::Server>(std::ref(m_context.io), m_context.config.playerPort,
				std::bind(&game::Connection::Create, std::ref(m_context.io), nullptr), m_context.bindAddress);
		}
		catch (const BindFailedException&)
		{
			ELOG("Could not bind on tcp port " << m_context.config.playerPort << "! Maybe there is another server instance running on this port?");
			return false;
		}

		m_connections += m_playerServer->connected().connect([this](std::shared_ptr<PlayerManager::Client> connection) { OnClientConnected(std::move(connection)); });
		m_playerServer->startAccept();

		// Not before players can come, for the login server would send some.
		ReportLoad();
		m_loadTimer.emplace(m_context.timers, constants::OneSecond, [this]()
		{
			ReportLoad();
			m_hubWait.Update();
			m_playerManager.ForEachPlayer([now = m_context.timers.GetNow()](Player& player) { player.Update(now); });
			m_keptSavesWriter.Update();
		});
		return true;
	}

	void Worker::ReportToHub()
	{
		// All in one go: nothing can change between the parts.
		m_playerManager.Report();
		m_worldManager.GetCharacterClaims().Report();
		m_nodeLinks.Report();
		m_playerManager.ForEachPlayer([this](Player& player) { m_modules.OnHubReturned(player); });
		m_context.bus.Send(m_context.bus.GetWorker(), Endpoint::Service(ServiceId::Gate), WorkerReported{});
		if (m_playerServer)
		{
			ReportLoad();
		}
	}

	void Worker::ReportLoad()
	{
		// In a realm of one process the login server knows where the players go.
		const ClusterSettings& cluster = m_context.config.cluster;
		const bool isAlone = cluster.role == RealmRole::All;
		m_playerManager.ReportLoad(isAlone ? "" : cluster.clientAddress, isAlone ? 0 : cluster.clientPort);
	}

	void Worker::OnClientConnected(std::shared_ptr<PlayerManager::Client> connection)
	{
		asio::ip::address address;
		try
		{
			address = connection->getRemoteAddress();
		}
		catch (const asio::system_error& error)
		{
			ELOG(error.what());
			return;
		}

		if (m_playerManager.HasPlayerCapacityBeenReached())
		{
			WLOG("Rejecting player connection from " << address << ": the configured capacity of "
				<< m_context.config.maxPlayers << " has been reached");
			connection->close();
			return;
		}

		if (!m_playerManager.CanAcceptFrom(address))
		{
			WLOG("Too many connections without a login, refusing a client from " << address);
			connection->close();
			return;
		}

		// See the login server: the largest client->realm packet is a chat message, so
		// 64 KiB is generous. Server<->server links keep the 16 MiB default.
		connection->SetMaxReceiveBufferSize(64 * 1024);

		auto player = std::make_shared<Player>(m_context.timers, m_playerManager, m_worldManager, m_databases.realm, connection, address.to_string(), m_context.project,
			m_modules, m_context.bus, m_groupSessions, m_followLinks, m_hubWait, m_realmBagHandover);
		ILOG("Incoming player connection from " << address);
		m_playerManager.AddPlayer(std::move(player));

		// Now we can start receiving data
		connection->startReceiving();
	}

	void Worker::LogOutAll()
	{
		if (m_playerServer)
		{
			m_playerServer->Stop();
		}
		m_playerManager.StopTakingPlayers();
		m_playerManager.DisconnectAll(auth::session_kick_reason::RealmShutdown);
	}

	void Worker::StopWhenSaved()
	{
		LogOutAll();
		// What is not given back stays taken for the other workers.
		FinishOnce([this]() { return m_playerManager.AreSessionsClosed() && m_worldManager.GetCharacterClaims().IsEmpty(); });
	}

	void Worker::FinishOnce(std::function<bool()> isDone)
	{
		if (m_finishDeadline == 0)
		{
			m_isDone = std::move(isDone);
			m_finishDeadline = m_context.timers.GetNow() + SaveLimit;
		}
	}

	void Worker::CheckFinished()
	{
		if (!m_isDone)
		{
			return;
		}

		const bool isDone = m_isDone();
		if (!isDone && m_context.timers.GetNow() < m_finishDeadline)
		{
			return;
		}
		if (!isDone)
		{
			WLOG("Not everything was saved in time - stopping anyway");
		}
		m_isDone = nullptr;
		finished();
	}

	void Worker::Close()
	{
		if (m_playerServer)
		{
			m_playerServer->Stop();
		}
		m_playerManager.DisconnectAll();
		m_nodeLinks.Stop();
	}
}

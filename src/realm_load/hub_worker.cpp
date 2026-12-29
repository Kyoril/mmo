// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_worker.h"
#include "load_identity.h"

#include "nodes/node_messages.h"
#include "services/directory/directory_messages.h"
#include "services/friends/friend_messages.h"
#include "services/groups/group_messages.h"
#include "services/guilds/guild_messages.h"
#include "services/operations/operations_messages.h"
#include "services/placement/placement_messages.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	namespace
	{
		/// As in PlayerManager::OpenSession.
		constexpr GameTime OpenLimit = constants::OneSecond * 10;

		/// As CharacterClaims::WaitLimit.
		constexpr GameTime ClaimLimit = constants::OneSecond * 15;

		/// Room for the numbers of one played worker.
		constexpr uint64 IdsPerWorker = 1ull << 40;

		constexpr uint32 MaxPlayers = 1000000;
	}

	HubWorker::HubWorker(MessageBus& bus, LoadReport& report, const uint64 firstCharacter, const uint32 index)
		: m_bus(bus)
		, m_report(report)
		, m_firstCharacter(firstCharacter)
		, m_lastId((index + 1) * IdsPerWorker)
	{
		m_sessionKey.setHexStr(load_identity::SessionKeyHex);
		HandleMessages();
	}

	void HubWorker::HandleMessages()
	{
		const Endpoint self = m_bus.GetWorker();
		const auto endByConnection = [this](const uint64 connection)
		{
			const auto it = std::ranges::find_if(m_sessions, [connection](const auto& entry) { return entry.second->connection == connection; });
			if (it != m_sessions.end())
			{
				Fail(SessionPtr(it->second), "kicked");
			}
		};
		m_bus.Handle<KickSession>(self, [endByConnection](Endpoint, const KickSession& message) { endByConnection(message.connection); });
		m_bus.Handle<KickCharacter>(self, [this](Endpoint, const KickCharacter& message)
		{
			if (const SessionPtr session = FindCharacter(message.character))
			{
				Fail(session, "kicked");
			}
		});
		m_bus.Handle<ChannelsEntered>(self, [this](Endpoint, const ChannelsEntered& message)
		{
			const SessionPtr session = FindCharacter(message.character);
			if (session && session->realmSession == message.session)
			{
				session->channels.clear();
				for (const ChannelEntry& entry : message.channels)
				{
					session->channels.push_back({ entry.channel, entry.room });
				}
			}
		});
		m_bus.Handle<MoveCharacter>(self, [this](Endpoint, const MoveCharacter& message)
		{
			const SessionPtr session = FindCharacter(message.character);
			if (!session || session->placement != message.session || session->state != State::InWorld)
			{
				return;
			}

			// Without a loading screen, as between nodes with a public address.
			Tell(ServiceId::Placement, TakeReservedPlace{ session->character, session->placement, message.target });
			SetInstance(*session, message.node, message.target);
			Tell(ServiceId::Placement, CharacterArrived{ session->character, session->placement });
		});

		// A real worker passes these on to its clients.
		const auto ignore = [&bus = m_bus, self]<class... T>(std::type_identity<T>...)
		{
			(bus.Handle<T>(self, [](Endpoint, const T&) {}), ...);
		};
		ignore(std::type_identity<ChannelChanged>(), std::type_identity<ChannelTexts>(), std::type_identity<FriendList>(), std::type_identity<FriendResult>(),
			std::type_identity<FriendStatus>(), std::type_identity<GroupRoster>(), std::type_identity<GroupDisbanded>(), std::type_identity<GroupResult>(),
			std::type_identity<GuildMembership>(), std::type_identity<GuildWorkers>(), std::type_identity<GuildResult>(), std::type_identity<GuildEventOccurred>(),
			std::type_identity<GuildText>(), std::type_identity<GuildRoster>(), std::type_identity<RemovedFromGuild>(), std::type_identity<QueueMoved>(),
			std::type_identity<ShardClosing>(), std::type_identity<InstancesReset>(), std::type_identity<CancelMove>(), std::type_identity<NodeKnown>(), std::type_identity<NodeGone>(),
			std::type_identity<MailArrived>());

		// What OperationsModule, PlayerManager and Worker listen to.
		const auto listen = [&bus = m_bus, self]<class... T>(std::type_identity<T>...)
		{
			(bus.Subscribe<T>(self, [](const T&) {}), ...);
		};
		listen(std::type_identity<MotdChanged>(), std::type_identity<TimeOfDayChanged>(), std::type_identity<ShutdownAnnounced>(), std::type_identity<SubsystemSwitched>(),
			std::type_identity<CharacterRenamed>(), std::type_identity<CharacterDeleted>());
		m_bus.Request<AskRealmState>(self, Endpoint::Service(ServiceId::Operations), {}, [](const std::optional<RealmStateKnown>&) {});
	}

	template<class T>
	void HubWorker::Tell(const ServiceId service, T message)
	{
		m_bus.Send(m_bus.GetWorker(), Endpoint::Service(service), std::move(message));
	}

	template<class T, class F>
	void HubWorker::Ask(const SessionPtr& session, const ServiceId service, T request, const HubRequest kind, const GameTime limit, F answered)
	{
		++m_openRequests;
		m_bus.Request<T>(m_bus.GetWorker(), Endpoint::Service(service), std::move(request),
			[this, weakSession = std::weak_ptr(session), kind, sent = m_bus.GetNow(), answered = std::move(answered)](const std::optional<typename T::Answer>& answer)
			{
				--m_openRequests;
				if (answer)
				{
					m_report.requests[static_cast<size_t>(kind)].Add(m_bus.GetNow() - sent);
				}
				else
				{
					++m_report.unansweredRequests;
				}

				const SessionPtr session = weakSession.lock();
				if (!session)
				{
					return;
				}
				if (!answer)
				{
					Fail(session, String("no answer to ") + GetName(kind));
					return;
				}
				answered(session, *answer);
			}, limit);
	}

	void HubWorker::Login(const uint32 client, const uint32 map)
	{
		const auto session = std::make_shared<Session>();
		session->client = client;
		session->character = m_firstCharacter + client;
		session->connection = MakeId();
		session->map = map;
		m_sessions[client] = session;

		const uint32 serverSeed = static_cast<uint32>(session->connection);
		const String account = load_identity::GetAccountName(client);
		Ask(session, ServiceId::Gate, VerifySession{ account, client, serverSeed, load_identity::GetProof(account, client, serverSeed, m_sessionKey) }, HubRequest::Verify, VerifyLimit,
			[this](const SessionPtr& session, const SessionVerified& verified) { OpenSession(session, verified); });
	}

	void HubWorker::OpenSession(const SessionPtr& session, const SessionVerified& verified)
	{
		if (verified.result != VerifyResult::Verified)
		{
			Fail(session, "the login server did not verify the client");
			return;
		}

		session->account = verified.account;
		Ask(session, ServiceId::Directory, mmo::OpenSession{ session->account, session->connection, verified.verification }, HubRequest::OpenSession, OpenLimit,
			[this](const SessionPtr& session, const SessionOpened& opened)
			{
				if (!opened.isOpen)
				{
					Fail(session, "a newer session has the account");
					return;
				}
				session->isOpen = true;
				Claim(session);
			});
	}

	void HubWorker::Claim(const SessionPtr& session)
	{
		session->claim = MakeId();
		Ask(session, ServiceId::Directory, ClaimCharacter{ session->character, session->claim }, HubRequest::Claim, ClaimLimit,
			[this](const SessionPtr& session, const CharacterClaimed& claimed)
			{
				if (!claimed.isGranted)
				{
					Fail(session, "the character is still taken");
					return;
				}

				// Player::m_sessionId is the number of the claim. What the directory answers is for the saves.
				session->realmSession = session->claim;
				LoadCharacter(session);
			});
	}

	void HubWorker::LoadCharacter(const SessionPtr& session)
	{
		session->isLoading = true;
		Ask(session, ServiceId::Friends, OpenFriendList{ session->character, session->realmSession }, HubRequest::OpenFriends, DefaultRequestLimit,
			[this](const SessionPtr& session, const FriendListOpened&)
			{
				Ask(session, ServiceId::Groups, OpenGroup{ session->character, session->realmSession }, HubRequest::OpenGroup, DefaultRequestLimit,
					[this](const SessionPtr& session, const GroupRoster& roster)
					{
						session->group = roster.group;
						session->isLoading = false;
						session->isOnline = true;
						Tell(ServiceId::Directory, CharacterEntered{ session->character, session->realmSession, MakeProfile(*session) });
						Place(session, session->map);
					});
			});
	}

	void HubWorker::Place(const SessionPtr& session, const uint32 map)
	{
		// Placement forgets the older session of the character on its own.
		session->placement = MakeId();
		PlaceCharacter request;
		request.character = session->character;
		request.session = session->placement;
		request.map = map;
		request.isLogin = session->state == State::LoggingIn;
		Ask(session, ServiceId::Placement, std::move(request), HubRequest::Place, PlacementLimit,
			[this, map](const SessionPtr& session, const CharacterPlaced& placed) { OnPlaced(session, map, placed); });
	}

	void HubWorker::OnPlaced(const SessionPtr& session, const uint32 map, const CharacterPlaced& placed)
	{
		if (placed.result != PlacementResult::Placed)
		{
			Fail(session, placed.result == PlacementResult::Queued ? "the world is full" : "no world node has the map");
			return;
		}

		session->map = map;
		SetInstance(*session, placed.node, placed.instance);

		const bool isLogin = std::exchange(session->state, State::InWorld) == State::LoggingIn;
		if (isLogin)
		{
			Tell(ServiceId::Directory, CharacterReachedWorld{ session->character, session->realmSession });
			Tell(ServiceId::Channels, EnterChannels{ session->character, session->realmSession, session->group, 0, {} });
		}
		Tell(ServiceId::Placement, CharacterArrived{ session->character, session->placement });
		(isLogin ? entered : mapChanged)(session->client);
	}

	void HubWorker::SetInstance(Session& session, const NodeId node, const InstanceId& instance)
	{
		const NodeId fromNode = std::exchange(session.node, node);
		const InstanceId from = std::exchange(session.instance, instance);
		if (from != instance)
		{
			instanceChanged(fromNode, from, node, instance);
		}
	}

	void HubWorker::Logout(const uint32 client)
	{
		if (const auto it = m_sessions.find(client); it != m_sessions.end())
		{
			End(SessionPtr(it->second));
		}
	}

	void HubWorker::End(const SessionPtr& session)
	{
		m_sessions.erase(session->client);
		if (session->isLoading)
		{
			Tell(ServiceId::Friends, CloseFriendList{ session->character, session->realmSession });
			Tell(ServiceId::Groups, CloseGroup{ session->character, session->realmSession });
		}
		if (session->placement != 0)
		{
			Tell(ServiceId::Placement, LeavePlacement{ session->character, session->placement, 0 });
		}
		if (session->isOnline)
		{
			Tell(ServiceId::Directory, CharacterLeft{ session->character, session->realmSession });
		}
		if (session->account != 0)
		{
			Tell(ServiceId::Directory, CloseSession{ session->account, session->connection });
		}
		if (session->claim != 0)
		{
			Tell(ServiceId::Directory, ReleaseCharacter{ session->character, session->claim, 0, 0 });
		}
		SetInstance(*session, 0, InstanceId());
	}

	void HubWorker::Fail(const SessionPtr& session, const String& reason)
	{
		End(session);
		failed(session->client, reason);
	}

	void HubWorker::ChangeMap(const uint32 client, const uint32 map)
	{
		const auto it = m_sessions.find(client);
		if (it == m_sessions.end() || it->second->state != State::InWorld)
		{
			return;
		}

		const SessionPtr session = it->second;
		session->state = State::ChangingMap;
		HoldPlace request;
		request.character = session->character;
		request.session = session->placement;
		request.map = map;
		Ask(session, ServiceId::Placement, std::move(request), HubRequest::Hold, PlacementLimit, [this, map](const SessionPtr& session, const PlaceHeld& held)
		{
			if (held.isHeld == 0)
			{
				++m_report.failures["no place on another map"];
				session->state = State::InWorld;
				return;
			}
			Place(session, map);
		});
	}

	void HubWorker::Whisper(const uint32 client, const String& name)
	{
		if (const auto it = m_sessions.find(client); it != m_sessions.end())
		{
			Ask(it->second, ServiceId::Directory, mmo::FindCharacter{ name }, HubRequest::Find, DefaultRequestLimit, [](const SessionPtr&, const CharacterFound&) {});
		}
	}

	bool HubWorker::WriteToChannel(const uint32 client)
	{
		const Session* const session = Find(client);
		if (!session || session->channels.empty())
		{
			return false;
		}
		Tell(ServiceId::Channels, SayInChannel{ session->character, session->channels.front().channel, "Does anybody want to go to the crypt?" });
		return true;
	}

	void HubWorker::ReportLoad()
	{
		WorkerLoad load{ static_cast<uint32>(m_sessions.size()), MaxPlayers, "127.0.0.1", 1 };
		if (m_reportedLoad != load)
		{
			m_reportedLoad = load;
			Tell(ServiceId::Gate, std::move(load));
		}
	}

	void HubWorker::Report()
	{
		std::vector<mmo::OpenSession> sessions;
		std::vector<CharactersReturned::Entry> characters;
		std::vector<ClaimsReturned::Entry> claims;
		for (const auto& [client, session] : m_sessions)
		{
			if (session->isOpen)
			{
				sessions.push_back({ session->account, session->connection });
			}
			if (session->isOnline)
			{
				characters.push_back({ session->character, session->realmSession, MakeProfile(*session), session->instance != InstanceId() });
			}
			if (session->realmSession != 0)
			{
				claims.push_back({ session->character, session->claim, session->realmSession });
			}
		}
		ForEachPart(sessions, [this](std::vector<mmo::OpenSession> part) { Tell(ServiceId::Directory, SessionsReturned{ std::move(part) }); });
		ForEachPart(characters, [this](std::vector<CharactersReturned::Entry> part) { Tell(ServiceId::Directory, CharactersReturned{ std::move(part) }); });
		ForEachPart(claims, [this](std::vector<ClaimsReturned::Entry> part) { Tell(ServiceId::Directory, ClaimsReturned{ std::move(part) }); });
		Tell(ServiceId::Placement, WorkerNodes{});

		for (const auto& [client, session] : m_sessions)
		{
			if (session->instance == InstanceId())
			{
				continue;
			}
			if (session->group != 0)
			{
				Tell(ServiceId::Groups, GroupReturned{ session->group });
			}
			Tell(ServiceId::Channels, EnterChannels{ session->character, session->realmSession, session->group, 0, session->channels });

			PlaceReturned place{ session->character, session->placement };
			place.instance = session->instance;
			place.node = session->node;
			place.isInWorld = 1;
			Tell(ServiceId::Placement, place);
		}
		Tell(ServiceId::Gate, WorkerReported{});
		m_reportedLoad.reset();
		ReportLoad();
	}

	const HubWorker::Session* HubWorker::Find(const uint32 client) const
	{
		const auto it = m_sessions.find(client);
		return it != m_sessions.end() ? it->second.get() : nullptr;
	}

	HubWorker::SessionPtr HubWorker::FindCharacter(const uint64 character) const
	{
		const auto it = character >= m_firstCharacter ? m_sessions.find(static_cast<uint32>(character - m_firstCharacter)) : m_sessions.end();
		return it != m_sessions.end() ? it->second : nullptr;
	}

	CharacterProfile HubWorker::MakeProfile(const Session& session) const
	{
		return { load_identity::GetCharacterName(session.client), 1, 0, 0 };
	}

	bool HubWorker::IsInWorld(const uint32 client) const
	{
		const Session* const session = Find(client);
		return session && session->state == State::InWorld;
	}

	uint64 HubWorker::GetGroup(const uint32 client) const
	{
		const Session* const session = Find(client);
		return session ? session->group : 0;
	}

	uint32 HubWorker::GetMap(const uint32 client) const
	{
		const Session* const session = Find(client);
		return session ? session->map : 0;
	}
}

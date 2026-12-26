// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_manager.h"
#include "player.h"

#include <algorithm>
#include <limits>
#include <vector>

#include "base/clock.h"
#include "base/macros.h"
#include "binary_io/string_sink.h"
#include "log/default_log_levels.h"

#include <cassert>


namespace mmo
{
	PlayerManager::PlayerManager(
	    size_t playerCapacity,
		const RealmState& realmState,
		MessageBus& bus,
		AfterWrites afterWrites)
		: m_bus(bus)
		, m_afterWrites(std::move(afterWrites))
		, m_presence(bus, bus.GetWorker().GetWorker())
		, m_playerCapacity(playerCapacity)
		, m_realmState(realmState)
	{
		m_bus.Handle<KickSession>(m_bus.GetWorker(), [this](Endpoint, const KickSession& message)
		{
			KickConnection(message.connection, message.hasReason ? std::optional(static_cast<auth::SessionKickReason>(message.reason)) : std::nullopt);
		});

		m_bus.Handle<KickCharacter>(m_bus.GetWorker(), [this](Endpoint, const KickCharacter& message)
		{
			if (Player* const player = GetPlayerByCharacterGuid(message.character))
			{
				const std::shared_ptr<Player> kicked = player->shared_from_this();
				kicked->Kick(auth::session_kick_reason::LoggedInElsewhere);
			}
		});

		// Clients keep the names they once asked for.
		m_bus.Subscribe<CharacterRenamed>(m_bus.GetWorker(), [this](const CharacterRenamed& event)
		{
			ForEachPlayer([&event](Player& player)
			{
				if (player.GetWorld())
				{
					player.SendName(event.character, event.name);
				}
			});
		});
	}

	PlayerManager::~PlayerManager()
	{
	}

	void PlayerManager::PlayerDisconnected(Player &player)
	{
		std::scoped_lock playerLock{ m_playerMutex };

		const auto position = m_positions.find(&player);
		ASSERT(position != m_positions.end());

		m_index.Remove(player);
		m_presence.ClearCharacter(player.GetSessionId());
		if (player.GetAccountId() != 0)
		{
			CloseSession(player.GetAccountId(), player.GetConnectionId());
		}

		m_byConnectionId.erase(player.GetConnectionId());
		m_players.erase(position->second);
		m_positions.erase(position);
	}

	void PlayerManager::CloseSession(const uint64 account, const uint64 connectionId)
	{
		++m_closingSessions;
		m_afterWrites(account, [this, account, connectionId]()
		{
			--m_closingSessions;
			m_openSessions.erase(connectionId);
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), mmo::CloseSession{ account, connectionId });
		});
	}

	void PlayerManager::OpenSession(const Player& player, std::function<void()> opened)
	{
		// The older session closes as soon as it is told to. If it does not, two sessions of one account would be worse
		// than a login that has to be repeated.
		constexpr GameTime openLimit = constants::OneSecond * 10;

		// Closed if the client leaves before the answer is here.
		m_openSessions[player.GetConnectionId()] = { player.GetAccountId() };
		m_bus.Request(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), mmo::OpenSession{ player.GetAccountId(), player.GetConnectionId(), player.GetVerification() },
			[this, account = player.GetAccountId(), connectionId = player.GetConnectionId(), opened = std::move(opened)](const std::optional<SessionOpened>& answer)
			{
				if (!answer)
				{
					ELOG("Could not open a session for account " << account << ": an older one did not end in time");
					KickConnection(connectionId, std::nullopt);
				}
				else if (answer->isOpen)
				{
					if (const auto session = m_openSessions.find(connectionId); session != m_openSessions.end())
					{
						session->second.isOpen = true;
					}
					opened();
				}
				// Otherwise an even newer session came or the account was kicked meanwhile, and the directory has this one kicked.
			}, openLimit);
	}

	void PlayerManager::Report()
	{
		std::vector<mmo::OpenSession> sessions;
		sessions.reserve(m_openSessions.size());
		for (const auto& [connectionId, session] : m_openSessions)
		{
			if (session.isOpen)
			{
				sessions.push_back({ session.account, connectionId });
			}
		}
		ForEachPart(sessions, [this](std::vector<mmo::OpenSession> part)
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), SessionsReturned{ std::move(part) });
		});
		m_presence.Report();
		m_reportedLoad.reset();
	}

	void PlayerManager::ReportLoad(const String& clientAddress, const uint16 clientPort)
	{
		constexpr size_t unlimited = std::numeric_limits<uint32>::max();
		WorkerLoad load{ static_cast<uint32>(GetPlayerCount()), static_cast<uint32>(std::min(m_playerCapacity, unlimited)), m_isTakingPlayers ? clientAddress : "", m_isTakingPlayers ? clientPort : uint16{ 0 } };
		if (m_reportedLoad != load)
		{
			m_reportedLoad = load;
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Gate), std::move(load));
		}
	}

	void PlayerManager::StopTakingPlayers()
	{
		m_isTakingPlayers = false;
		ReportLoad("", 0);
	}

	void PlayerManager::OnCharacterChanged(Player& player)
	{
		std::scoped_lock playerLock{ m_playerMutex };
		if (player.HasCharacterGuid())
		{
			m_index.SetCharacter(player, player.GetCharacterGuid(), player.GetCharacterName());
			m_presence.SetCharacter(player.GetSessionId(), player.GetCharacterGuid(),
				{ player.GetCharacterName(), static_cast<uint8>(player.GetCharacterLevel()), player.GetCharacterRace(), player.GetCharacterClass() });
		}
		else
		{
			m_index.ClearCharacter(player);
			m_presence.ClearCharacter(player.GetSessionId());
		}
	}

	void PlayerManager::OnReachedWorld(const Player& player)
	{
		m_presence.ReachWorld(player.GetSessionId());
	}

	void PlayerManager::OnLevelChanged(const Player& player)
	{
		m_presence.SetLevel(player.GetSessionId(), static_cast<uint8>(player.GetCharacterLevel()));
	}

	void PlayerManager::NotifyMail(const uint64 characterGuid)
	{
		m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Directory), mmo::NotifyMail{ characterGuid });
	}

	bool PlayerManager::HasPlayerCapacityBeenReached()
	{
		std::scoped_lock playerLock{ m_playerMutex };
		return m_players.size() >= m_playerCapacity;
	}

	bool PlayerManager::CanAcceptFrom(const asio::ip::address& address) const
	{
		UnauthenticatedCounter counter(address);

		std::scoped_lock playerLock{ m_playerMutex };
		for (const auto& player : m_players)
		{
			if (!player->IsAuthenticated())
			{
				asio::error_code error;
				counter.Add(asio::ip::make_address(player->GetAddress(), error));
			}
		}

		return counter.Allows(m_unauthenticatedLimits);
	}

	void PlayerManager::OnConnectionClosing(const std::shared_ptr<Client>& connection)
	{
		m_closingConnections.Add(connection, GetAsyncTimeMs());
	}

	void PlayerManager::CheckConnections(const GameTime now)
	{
		m_closingConnections.Sweep(now);

		// Collected first: a kick removes the player from the list
		std::vector<std::shared_ptr<Player>> dropped;
		{
			std::scoped_lock playerLock{ m_playerMutex };
			for (const auto& player : m_players)
			{
				if (!player->IsAuthenticated() && now >= player->GetConnectedAt() + m_unauthenticatedLimits.timeout)
				{
					dropped.push_back(player);
				}
				else if (player->GetPendingSendSize() > MaxPendingSendSize)
				{
					WLOG("Client " << player->GetAddress() << " does not read what it is sent, disconnecting it");
					dropped.push_back(player);
				}
			}
		}

		for (const auto& player : dropped)
		{
			player->Kick();
		}
	}

	size_t PlayerManager::GetPlayerCount() const
	{
		std::scoped_lock playerLock{ m_playerMutex };
		return m_players.size();
	}

	void PlayerManager::AddPlayer(std::shared_ptr<Player> added)
	{
		std::scoped_lock playerLock{ m_playerMutex };

		assert(added);
		added->SetConnectionId(m_nextConnectionId++);
		m_byConnectionId[added->GetConnectionId()] = added.get();
		m_positions[added.get()] = m_players.insert(m_players.end(), added);

		// Challenge the newly connected client for authentication
		added->SendAuthChallenge();
	}

	void PlayerManager::KickConnection(const uint64 connectionId, const std::optional<auth::SessionKickReason> reason)
	{
		// The kick removes the player from this manager, which takes the same mutex.
		std::shared_ptr<Player> player;
		{
			std::scoped_lock playerLock{ m_playerMutex };
			if (const auto it = m_byConnectionId.find(connectionId); it != m_byConnectionId.end())
			{
				player = it->second->shared_from_this();
			}
		}

		if (player)
		{
			player->Kick(reason);
		}
	}

	Player* PlayerManager::GetPlayerByCharacterGuid(const uint64 characterGuid)
	{
		std::scoped_lock playerLock{ m_playerMutex };

		Player* player = m_index.FindByCharacter(characterGuid);
		ASSERT(!player || player->GetCharacterGuid() == characterGuid);
		return player;
	}

	Player* PlayerManager::GetPlayerByCharacterName(const String& characterName)
	{
		std::scoped_lock playerLock{ m_playerMutex };
		return m_index.FindByCharacterName(characterName);
	}

	void PlayerManager::DisconnectAll(const std::optional<auth::SessionKickReason> reason)
	{
		// Copy the list out under the lock first: Kick() removes the player from this manager,
		// which takes the same mutex.
		std::vector<std::shared_ptr<Player>> players;
		{
			std::scoped_lock playerLock{ m_playerMutex };
			players.assign(m_players.begin(), m_players.end());
		}

		for (const auto& player : players)
		{
			player->Kick(reason);
		}
	}

	void PlayerManager::ForEachPlayer(std::function<void(Player&)> callback) const
	{
		std::scoped_lock playerLock{ m_playerMutex };

		for (auto& player : m_players)
		{
			callback(*player);
		}
	}

	void PlayerManager::SetWaiting(const uint64 characterGuid, Player& player)
	{
		m_waiting[characterGuid] = &player;
	}

	void PlayerManager::ClearWaiting(const uint64 characterGuid, const Player& player)
	{
		if (const auto it = m_waiting.find(characterGuid); it != m_waiting.end() && it->second == &player)
		{
			m_waiting.erase(it);
		}
	}

	Player* PlayerManager::FindWaiting(const uint64 characterGuid) const
	{
		const auto it = m_waiting.find(characterGuid);
		return it != m_waiting.end() ? it->second : nullptr;
	}
}

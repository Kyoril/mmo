// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_manager.h"
#include "player.h"

#include <vector>
#include "motd_manager.h"

#include "base/clock.h"
#include "base/macros.h"
#include "binary_io/string_sink.h"
#include "log/default_log_levels.h"

#include <cassert>


namespace mmo
{
	PlayerManager::PlayerManager(
	    size_t playerCapacity,
		MOTDManager& motdManager,
		MessageBus& bus)
		: m_bus(bus)
		, m_presence(bus, LocalWorker)
		, m_playerCapacity(playerCapacity)
		, m_motdManager(motdManager)
	{
		// Subscribe to MOTD changes
		m_motdChangedConnection = motdManager.motdChanged.connect(this, &PlayerManager::BroadcastMessageOfTheDay);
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
		m_presence.RemoveSession(player.GetSessionId());
		m_players.erase(position->second);
		m_positions.erase(position);
	}

	void PlayerManager::OnAuthenticated(Player& player)
	{
		std::scoped_lock playerLock{ m_playerMutex };
		m_index.SetAccount(player, player.GetAccountId(), player.GetAccountName());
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

	void PlayerManager::OnCharacterDeleting(const uint64 characterGuid)
	{
		m_bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Directory), DeleteCharacter{ characterGuid });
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
		added->SetSessionId(m_presence.AddSession());
		m_positions[added.get()] = m_players.insert(m_players.end(), added);

		// Challenge the newly connected client for authentication
		added->SendAuthChallenge();
	}

	void PlayerManager::KickPlayerByAccountId(const uint64 accountId, const std::optional<auth::SessionKickReason> reason)
	{
		// Every session of the account goes, not just the first match. An account is not supposed
		// to hold more than one, but if it somehow does -- sessions that predate the login server
		// learning about this account, say -- then leaving the extras behind would defeat the point
		// of the kick.
		//
		// Collected in a scope so that the mutex is held only as long as it is really needed: the
		// kick removes the player from this manager, which takes the same mutex.
		std::vector<std::shared_ptr<Player>> players;
		{
			std::scoped_lock playerLock{ m_playerMutex };

			for (Player* player : m_index.GetByAccount(accountId))
			{
				players.push_back(player->shared_from_this());
			}
		}

		for (const auto& player : players)
		{
			player->Kick(reason);
		}
	}

	void PlayerManager::KickOtherSessionsForAccount(const uint64 accountId, const Player& except, const auth::SessionKickReason reason)
	{
		std::vector<std::shared_ptr<Player>> displaced;
		{
			std::scoped_lock playerLock{ m_playerMutex };

			for (Player* player : m_index.GetByAccount(accountId))
			{
				if (player != &except)
				{
					displaced.push_back(player->shared_from_this());
				}
			}
		}

		for (const auto& player : displaced)
		{
			ILOG("Displacing older session of account " << player->GetAccountName()
				<< " (" << accountId << ") because it authenticated again on this realm");
			player->Kick(reason);
		}
	}

	Player* PlayerManager::GetPlayerByAccountName(const String& accountName)
	{
		std::scoped_lock playerLock{ m_playerMutex };
		return m_index.FindByAccountName(accountName);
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

	const String& PlayerManager::GetMessageOfTheDay() const
	{
		return m_motdManager.GetMessageOfTheDay();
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

	void PlayerManager::BroadcastMessageOfTheDay(const String& motd)
	{
		// Send MOTD to all connected players who have loaded a character
		ForEachPlayer([&motd](Player& player) {
			// Only send to players that have loaded a character and are in the world
			if (player.HasCharacterGuid())
			{
				player.SendMessageOfTheDay(motd);
			}
		});
	}

	void PlayerManager::BroadcastShutdownCountdown(const uint32 seconds)
	{
		ForEachPlayer([seconds](Player& player)
		{
			if (player.HasCharacterGuid())
			{
				player.SendShutdownCountdown(seconds);
			}
		});
	}

	void PlayerManager::OnInstanceDestroyed(InstanceId instanceId)
	{
		ForEachPlayer([&instanceId](Player& player) {
			player.ClearDungeonBindingByInstanceId(instanceId);
		});

		instanceDestroyed(instanceId);
	}
}

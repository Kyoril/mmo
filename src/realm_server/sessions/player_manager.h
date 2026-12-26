// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "base/non_copyable.h"
#include "base/signal.h"
#include "game/game.h"
#include "game_protocol/game_connection.h"
#include "network/peer_address.h"
#include "auth_protocol/auth_protocol.h"
#include "after_writes.h"
#include "session_index.h"
#include "session_limits.h"
#include "session_presence.h"
#include "services/gate/gate_messages.h"
#include <memory>
#include <mutex>
#include <list>
#include <map>
#include <optional>
#include <functional>
#include <unordered_map>

namespace mmo
{
	class Player;
	class RealmState;

	/// Manages all connected players.
	///
	/// **Threading:** the realm server runs its io work on a single thread (see
	/// maxNetworkThreads in program.cpp), and this class is written for that. The mutex below
	/// guards the list against the database worker thread touching it; it does **not** make a
	/// returned Player* safe to hold. A raw pointer taken from here is valid only until the
	/// current handler returns, because the lifetime it points at is owned by this list.
	///
	/// Raising the realm server's thread count therefore requires converting these lookups to
	/// shared_ptr and routing cross-session calls through AbstractConnection::Post first -- the
	/// same change the login server received. Do not raise it without that. See
	/// docs/testing-servers.md.
	class PlayerManager final : public NonCopyable
	{
	public:

		typedef std::list<std::shared_ptr<Player>> Players;
		typedef game::EncryptedConnection<game::Protocol> Client;

		/// Bytes that may wait to be sent to one client, as on the world nodes.
		static constexpr size_t MaxPendingSendSize = 8 * 1024 * 1024;

	public:

		/// Initializes a new instance of the player manager class.
		/// @param playerCapacity The maximum number of connections that can be connected at the same time.
		explicit PlayerManager(
		    size_t playerCapacity,
			const RealmState& realmState,
			MessageBus& bus,
			AfterWrites afterWrites
		);
		~PlayerManager();

		/// Notifies the manager that a player has been disconnected which will
		/// delete the player instance.
		void PlayerDisconnected(Player &player);

		/// Has to be called once the login server verified a player. Older sessions of the account are kicked, on whichever
		/// worker they are.
		/// @param opened Called when they are gone. Not called if the player has to go instead: it is kicked then.
		void OpenSession(const Player& player, std::function<void()> opened);

		/// Tells the directory that the session of a connection is over, as soon as its data is written.
		void CloseSession(uint64 account, uint64 connectionId);

		/// Tells a hub that has taken this worker over which sessions there are and what they play. ReportLoad has to follow.
		void Report();

		/// Tells the gate how full this worker is, if that has changed. To be called about once a second.
		/// @param clientAddress,clientPort Where players reach this worker, see WorkerLoad.
		void ReportLoad(const String& clientAddress, uint16 clientPort);

		/// Has the gate send no more players here, whatever is reported later. For a worker that stops: without players it would
		/// be the one with the most room.
		void StopTakingPlayers();

		/// Whether the directory was told of every session that is over. Until then nobody else can log in to its account.
		[[nodiscard]] bool AreSessionsClosed() const { return m_closingSessions == 0; }

		/// Has to be called whenever a player got a character or lost it, so that it is found by it.
		void OnCharacterChanged(Player& player);

		/// Has to be called when the character of a player entered the world after logging in.
		void OnReachedWorld(const Player& player);

		/// Has to be called whenever the level of a player's character may have changed.
		void OnLevelChanged(const Player& player);

		/// Has to be called when a character got mail. It hears of it if it is online, on whichever worker.
		void NotifyMail(uint64 characterGuid);

		/// Determines whether the player capacity limit has been reached.
		bool HasPlayerCapacityBeenReached();

		/// Determines whether one more connection from an address is accepted, going by the connections
		/// that have not signed in yet.
		bool CanAcceptFrom(const asio::ip::address& address) const;

		/// Has to be called when the server has closed the connection of a player.
		void OnConnectionClosing(const std::shared_ptr<Client>& connection);

		/// Disconnects clients that never sign in or do not read what they are sent. Call this regularly.
		/// @param now Time of the server.
		void CheckConnections(GameTime now);

		/// Gets the number of players currently connected to this realm.
		size_t GetPlayerCount() const;

		/// Adds a new player instance to the manager.
		void AddPlayer(std::shared_ptr<Player> added);

		/// Gets a player by character guid.
		Player* GetPlayerByCharacterGuid(uint64 characterGuid);

		/// Gets a player by character name.
		Player* GetPlayerByCharacterName(const String& characterName);

		/// Gets what this worker knows of the whole realm: message of the day, time of day, switched features.
		[[nodiscard]] const RealmState& GetRealmState() const { return m_realmState; }

		/// Execute a function for each connected player.
		void ForEachPlayer(std::function<void(Player&)> callback) const;

		/// Disconnects every managed player. Used at shutdown so clients see a closed connection
		/// rather than a socket that simply stops answering.
		/// @param reason Sent to each client before the disconnect, if set.
		///
		/// Unlike the login server's equivalent this calls Kick() directly: the realm server runs
		/// all io work on one thread (see maxNetworkThreads in program.cpp), so the shutdown
		/// handler is already on the thread that owns every connection.
		void DisconnectAll(std::optional<auth::SessionKickReason> reason = std::nullopt);

		/// Gets a number that nothing else on this worker has.
		[[nodiscard]] uint64 GenerateId() { return ++m_lastId; }

		/// A character waits in the login queue. It is not loaded meanwhile, so it cannot be found as usual.
		void SetWaiting(uint64 characterGuid, Player& player);

		/// Has to be called when a character no longer waits, or its player is gone.
		void ClearWaiting(uint64 characterGuid, const Player& player);

		/// Gets the player whose character waits in the login queue, or nullptr.
		[[nodiscard]] Player* FindWaiting(uint64 characterGuid) const;

	private:

		/// Kicks a player by the id of its connection, if it is still there.
		void KickConnection(uint64 connectionId, std::optional<auth::SessionKickReason> reason);

	private:

		Players m_players;
		/// Where each player is in m_players.
		std::unordered_map<const Player*, Players::iterator> m_positions;
		SessionIndex<Player> m_index;
		uint64 m_nextConnectionId = 1;
		std::unordered_map<uint64, Player*> m_byConnectionId;

		MessageBus& m_bus;
		AfterWrites m_afterWrites;

		/// Tells the directory who is online here.
		SessionPresence m_presence;
		size_t m_playerCapacity;

		/// What the gate knows.
		std::optional<WorkerLoad> m_reportedLoad;
		bool m_isTakingPlayers = true;

		struct OpenedSession
		{
			uint64 account = 0;

			/// Whether the directory has answered.
			bool isOpen = false;
		};

		/// The sessions the directory was asked for, by connection.
		std::map<uint64, OpenedSession> m_openSessions;

		/// How many sessions are over but not written yet.
		size_t m_closingSessions = 0;
		UnauthenticatedLimits m_unauthenticatedLimits;
		ClosingConnections<Client> m_closingConnections;
		mutable std::mutex m_playerMutex;
		const RealmState& m_realmState;
		uint64 m_lastId = 0;

		/// By character.
		std::unordered_map<uint64, Player*> m_waiting;
	};
}

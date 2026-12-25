// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_manager.h"
#include "realm_workers.h"
#include "database.h"
#include "base/non_copyable.h"
#include "auth_protocol/auth_protocol.h"
#include "auth_protocol/srp_server.h"
#include "auth_protocol/auth_connection.h"
#include "base/signal.h"
#include "base/big_number.h"
#include <optional>
#include <atomic>
#include <memory>
#include <functional>
#include <map>
#include <set>
#include <vector>
#include <cassert>

#include "base/countdown.h"

namespace mmo
{
	class AsyncDatabase;

	/// This class represents a realm connction on the login server.
	class Realm final
		: public NonCopyable
		, public auth::IConnectionListener
		, public std::enable_shared_from_this<Realm>
	{
	public:
		typedef AbstractConnection<auth::Protocol> Client;
		typedef std::function<PacketParseResult(auth::IncomingPacket &)> PacketHandler;

	public:
		explicit Realm(
			RealmManager &manager,
			AsyncDatabase &database,
			std::shared_ptr<Client> connection,
			const std::string &address,
			TimerQueue& timerQueue);

		/// Requests a disconnect from any thread. The teardown itself runs on the connection's
		/// strand.
		///
		/// Destroy() tears down state that the connection's own handlers also touch, so it may
		/// only run on the strand. Callers that are not on it -- the shutdown handler, above all
		/// -- must come through here.
		void PostDestroy();

		/// Gets the player connection class used to send packets to the client.
		inline Client &GetConnection() { assert(m_connection); return *m_connection; }
		/// Gets the player manager which manages all connected players.
		inline RealmManager &GetManager() const { return m_manager; }
		/// Determines whether the realm is authentificated.
		/// @returns true if the realm is authentificated.
		inline bool IsAuthentificated() const { return m_authenticated; }
		/// Gets the name of the realm.
		inline const std::string &GetRealmName() const { return m_realmName; }
		/// Gets the realm id.
		inline uint32 GetRealmId() const { return m_realmId; }
		/// Realm address string.
		inline const std::string& GetAddress() const { return m_address; }
		/// Gets where the next client connects: the address in the database, or the one of a worker if the realm has any.
		/// Safe to call from any thread.
		/// @param accountId The account of the client.
		/// @returns Nothing if there is no worker that takes players.
		[[nodiscard]] std::optional<RealmAddress> ChooseAddress(uint64 accountId);
		/// Gets the number of players currently connected to this realm, as last reported via ping.
		inline uint32 GetPlayerCount() const { return m_playerCount; }
		/// Gets the player capacity the realm list population is measured against.
		inline uint32 GetCapacity() const { return m_capacity.load(std::memory_order_relaxed); }
		/// Sets the capacity, e.g. after an administrator changed it. Safe to call from any thread.
		inline void SetCapacity(const uint32 capacity) { m_capacity.store(capacity, std::memory_order_relaxed); }

	public:
		/// Tells this realm to drop every session belonging to an account, and why. Does nothing if
		/// the realm has not authenticated yet.
		void NotifyAccountKicked(uint64 accountId, auth::SessionKickReason reason);

		/// Tells this realm that accounts were deleted. Does nothing if the realm has not authenticated yet. Safe to call
		/// from any thread.
		void NotifyAccountDeletionsAvailable();

		/// Marks this realm as logged in without running the SRP exchange. For tests only.
		/// @param address,port What the database has for the realm list.
		void SetAuthenticatedForTest(uint32 realmId, const std::string& address = "", uint16 port = 0);

		/// Reloads this realm's feature requirements from the database (asynchronously).
		void ReloadRequirements();

		/// Determines whether an account holding the given active feature ids is allowed to see this realm.
		bool IsVisibleTo(const std::set<uint32>& accountFeatures) const;

		/// Determines whether an account holding the given active feature ids is allowed to log in to this realm.
		/// Logging in also requires all visibility features (you can't enter a realm you can't see).
		bool CanLoginWith(const std::set<uint32>& accountFeatures) const;

	public:
		/// Registers a packet handler.
		void RegisterPacketHandler(uint8 opCode, PacketHandler &&handler);
		/// Syntactic sugar implementation of RegisterPacketHandler to avoid having to use std::bind.
		template <class Instance, class Class, class... Args1>
		void RegisterPacketHandler(uint8 opCode, Instance& object, PacketParseResult(Class::*method)(Args1...))
		{
			RegisterPacketHandler(opCode, [&object, method](Args1... args) {
				return (object.*method)(Args1(args)...);
			});
		}
		/// Clears a packet handler so that the opcode is no longer handled.
		void ClearPacketHandler(uint8 opCode);

	private:
		RealmManager &m_manager;
		std::shared_ptr<Client> m_connection;
		/// This session's view of the database. Held by value rather than by reference because it
		/// is not the server's shared instance: its results are bound to this connection's strand.
		/// See MakeStrandBoundDatabase. Declared after m_connection, which it is built from.
		AsyncDatabase m_database;
		std::string m_address;					// IP address of the realm server in string format
		std::string m_realmName;				// Realm name
		std::string m_realmListAddress;			// Address of the realm server which will appear in the realm list
		uint16 m_realmListPort;					// Port of the realm server which will appear in the realm list.
		uint8 m_version1;						// Major version: X.0.0.00000
		uint8 m_version2;						// Minor version: 0.X.0.00000
		uint8 m_version3;						// Patch version: 0.0.X.00000
		uint16 m_build;							// Build version: 0.0.0.XXXXX
		uint32 m_realmId;						// Realm ID
		uint32 m_authProtocol;
		uint32 m_gameProtocol;
		std::vector<RealmFeatureRequirement> m_requirements;	// Cached feature requirements for this realm (loaded after auth)

		/// Guards m_requirements, which is replaced from the database result dispatcher and read
		/// while building a player's realm list -- on the login server those are different io
		/// threads. Mutable so the const accessors can take it.
		mutable std::mutex m_requirementsMutex;
		std::map<uint8, PacketHandler> m_packetHandlers;
		std::mutex m_packetHandlerMutex;

		Countdown m_pingTimeoutCountdown;
		scoped_connection m_pingTimeoutConnection;

		/// Whether this realm link has already been torn down. Only ever touched on the
		/// connection's strand. See Destroy() for why a second teardown is reachable.
		bool m_destroyed = false;

	private:
		BigNumber m_sessionKey;
		std::optional<SrpServer> m_srp;
		BigNumber m_reconnectProof;
		BigNumber m_reconnectKey;
		SHA1Hash m_m2;
		bool m_authenticated;

		GameTime m_lastPing = 0;
		uint32 m_playerCount = 0;				// Players connected to this realm, reported via ping
		std::atomic<uint32> m_capacity{ DefaultRealmCapacity };	// Read by player sessions and REST handlers

		/// Belongs to this connection, so it is forgotten with it.
		RealmWorkers m_workers;

		/// How many verifications were asked for so far. Used on the strand of the connection only, as the next one.
		uint64 m_lastVerification = 0;

		/// The last verification that was open when an account was banned or deleted. It may have read the account before that.
		/// Never cleared: it grows by a few bytes per ban while a realm is connected.
		std::unordered_map<uint64, uint64> m_refusedUpTo;

		/// Number of bytes used to store m_s.
		static constexpr int ByteCountS = 32;
		/// Number of bytes used by a sha1 hash. Taken from OpenSSL.
		static constexpr int ShaDigestLength = 20;

	private:
		/// Closes the connection if still connected.
		void Destroy();
		/// @copydoc wow::auth::IConnectionListener::connectionLost()
		void connectionLost() override;
		/// @copydoc wow::auth::IConnectionListener::connectionMalformedPacket()
		void connectionMalformedPacket() override;
		/// @copydoc wow::auth::IConnectionListener::connectionPacketReceived()
		PacketParseResult connectionPacketReceived(auth::IncomingPacket &packet) override;

	private:
		/// Send auth proof result to the realm server.
		void SendAuthProof(auth::AuthResult result);
		/// Send the auth session result back to the realm server.
		void SendAuthSessionResult(uint64 requestId, auth::AuthResult result, uint64 accountId, uint8 gmLevel, BigNumber sessionKey, const std::vector<std::string>& features);

		/// Schedules the next ping timeout check.
		void QueueNextPingTimeoutCheck();

	private:

		/// Handles an incoming packet with packet id LogonChallenge.
		/// @param packet The packet data.
		PacketParseResult HandleLogonChallenge(auth::IncomingPacket &packet);

		/// Handles an incoming packet with packet id LogonProof.
		/// @param packet The packet data.
		PacketParseResult HandleLogonProof(auth::IncomingPacket &packet);

		/// Handles incoming ClientAuthSession packets from a realm server.
		PacketParseResult OnClientAuthSession(auth::IncomingPacket &packet);

		/// Accepts the packets of a realm that is logged in from now on.
		void AcceptRealmPackets();

		/// Handles the question for deleted accounts.
		PacketParseResult OnAccountDeletionsRequest(auth::IncomingPacket& packet);

		/// Handles the list of workers.
		PacketParseResult OnWorkers(auth::IncomingPacket& packet);

		/// Handles ping from the realm.
		PacketParseResult OnPing(auth::IncomingPacket& packet);
	};
}

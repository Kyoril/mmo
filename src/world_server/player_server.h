// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "game_protocol/game_server.h"
#include "game_protocol/node_ticket.h"

#include "asio/io_service.hpp"
#include "asio/ip/address.hpp"
#include "asio/steady_timer.hpp"

#include <chrono>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

namespace mmo
{
	/// Why a client's connection to this node ended without the node wanting it.
	enum class ClientLossReason : uint8
	{
		/// The network or the client.
		ConnectionLost,

		/// The client broke a rule: malformed packets, too many or too large ones, or it does not read.
		Violation
	};

	/// What the node's player server needs to know from, and tells to, the rest of the node.
	class IPlayerServerHost
	{
	public:
		/// What a valid ticket stands for.
		struct TicketInfo
		{
			uint64 characterGuid { 0 };
			uint8 gmLevel { 0 };
			game::NodeKey key {};

			/// The character is not here yet: its client waits until PlayerServer::Activate.
			bool isReservation { false };
		};

	public:
		virtual ~IPlayerServerHost() = default;

		/// Looks up a ticket without using it up.
		virtual std::optional<TicketInfo> FindTicket(uint64 ticketId) = 0;

		/// A client has proven that it holds the character's ticket, and can receive packets now.
		virtual void OnClientReady(uint64 characterGuid) = 0;

		/// A packet of the client that it is allowed to send to a node.
		virtual void OnClientPacket(uint64 characterGuid, uint16 opCode, std::vector<uint8>& body) = 0;

		/// The connection of a character is gone. Not called for one that Farewell ended.
		virtual void OnClientLost(uint64 characterGuid, ClientLossReason reason) = 0;

		/// The client of a reserved character has proven that it holds the ticket, and waits.
		virtual void OnWaitingClientReady(uint64 characterGuid, uint64 ticketId) = 0;

		/// The connection of a waiting client is gone. Not called for one that DropWaiting ended.
		virtual void OnWaitingClientLost(uint64 characterGuid, uint64 ticketId) = 0;
	};

	/// Limits that protect the node from its clients, and the pace at which it sends.
	struct PlayerServerLimits
	{
		/// How long packets may wait for others to the same client, to go out in one write. Every write is a call
		/// into the operating system, which costs more than the packet itself. 0 sends as soon as the node has
		/// handled what is due.
		std::chrono::milliseconds sendInterval { 10 };

		/// All times are in ticks.
		std::chrono::milliseconds tickInterval { 1000 };
		uint32 handshakeTicks { 10 };
		uint32 silenceTicks { 90 };
		uint32 farewellTicks { 10 };

		/// Connections that have not proven themselves yet, in total and per address.
		size_t maxUnproven { 256 };
		size_t maxUnprovenPerAddress { 16 };

		uint32 maxHandshakePacketSize { 1024 };
		uint32 maxPacketSize { 64 * 1024 };
		uint32 packetsPerSecond { 200 };
		uint32 packetBurst { 600 };

		/// Bytes that may wait to be sent to one client.
		size_t maxPendingSendSize { 8 * 1024 * 1024 };
	};

	/// Accepts the clients that connect to this node directly and carries their packets.
	class PlayerServer final : public NonCopyable
	{
	public:
		explicit PlayerServer(asio::io_service& ioService, IPlayerServerHost& host, PlayerServerLimits limits = {});
		~PlayerServer();

	public:
		/// Starts listening.
		/// @param bindAddress Tests pass the loopback address.
		/// @returns false if the port cannot be used.
		bool Start(uint16 port, const asio::ip::address& bindAddress = asio::ip::address_v4::any());

		/// Stops listening and closes every connection. Nothing is reported to the host any more.
		void Stop();

		/// Whether the character's client is connected.
		[[nodiscard]] bool IsConnected(uint64 characterGuid) const;

		/// Sends a complete packet, header included, together with what else goes to the client within the
		/// send interval. Dropped if the client is not connected.
		void Send(uint64 characterGuid, const std::vector<char>& packet);

		/// Ends the connection of a character on purpose, after everything sent before has arrived.
		void Farewell(uint64 characterGuid);

		/// The character of a waiting client is here now: packets flow from here on.
		/// @returns false if no client waits with that ticket.
		bool Activate(uint64 characterGuid, uint64 ticketId);

		/// Ends the connection of a waiting client.
		void DropWaiting(uint64 ticketId);

	private:
		class Session;

		void OnAccepted(const std::shared_ptr<game::Connection>& connection);
		void ScheduleTick();
		void OnTick();

		/// Has the session flushed when the send interval is over.
		void QueueFlush(const std::shared_ptr<Session>& session);

		/// Takes the session out of all lists.
		void Forget(const std::shared_ptr<Session>& session);

	private:
		asio::io_service& m_ioService;
		IPlayerServerHost& m_host;
		PlayerServerLimits m_limits;
		std::unique_ptr<game::Server> m_server;
		asio::steady_timer m_tickTimer;

		/// Runs while m_unflushed holds anybody.
		asio::steady_timer m_flushTimer;

		/// Sessions with collected packets, each of them once.
		std::vector<std::shared_ptr<Session>> m_unflushed;

		/// Set by Stop(). A tick that is due already cannot be cancelled and must not schedule the next one, or the node never exits.
		bool m_isStopped { false };

		/// Every open connection.
		std::set<std::shared_ptr<Session>> m_sessions;

		/// Proven connections by character, except those that were told farewell.
		std::map<uint64, std::shared_ptr<Session>> m_byCharacter;

		/// Proven connections of reserved characters by ticket. The same character may still play over
		/// another connection to this node.
		std::map<uint64, std::shared_ptr<Session>> m_waiting;
	};
}

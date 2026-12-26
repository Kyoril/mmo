// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_link.h"
#include "message_bus.h"

#include "base/signal.h"
#include "realm_link/link_client.h"

#include <memory>
#include <vector>

namespace mmo
{
	/// The side of a worker: logs in at the hub and keeps the link to it.
	///
	/// Main thread only.
	class HubConnector final : public NonCopyable
	{
	public:
		/// @param now Gets the current time.
		explicit HubConnector(asio::io_service& io, MessageBus& bus, std::function<GameTime()> now);

		~HubConnector() override;

	public:
		/// Fired once when the hub has let this worker in. The bus has the number of the worker and the way to the
		/// services, so whoever needs them can be created now.
		signal<void(WorkerId self)> ready;

		/// Fired instead of ready, after hubLost, when another hub has taken this worker over with its number. It knows nothing about the players
		/// here yet, so it has to be told.
		signal<void(WorkerId self)> adopted;

		/// Fired once when the hub is given up. The bus has no way to the services any more. The attempts to reach the hub go on.
		signal<void()> hubLost;

		/// Fired once after hubLost, when it is certain that the hub has forgotten this worker: it was restarted, or said goodbye. The connector
		/// has stopped then.
		signal<void()> hubReplaced;

		/// Fired with all the other workers whenever one came or was lost. Not before ready.
		signal<void(const std::vector<KnownPeer>& peers)> peersChanged;

	public:
		/// Connects, and goes on trying until the hub lets the worker in.
		/// @param name The name in capital letters.
		/// @param passwordHash SHA1 of "NAME:PASSWORD", both in capital letters.
		/// @param publicPeerAddress,peerPort Where other workers reach this one.
		void Login(const String& address, uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicPeerAddress, uint16 peerPort);

		/// Whether there is a connection to the hub now.
		[[nodiscard]] bool IsConnected() const { return m_client.IsConnected(); }

		/// Checks the connection and builds it again. To be called several times a second.
		void Update() { m_client.Update(); }

		/// Closes the connection, without any signal.
		void Stop();

	private:
		/// The services are at the other end of the link from now on.
		void AddRoute(WorkerId self);
		[[nodiscard]] PacketParseResult OnReceived(auth::IncomingPacket& packet) const;
		void RemoveRoute();

	private:
		MessageBus& m_bus;
		LinkClient m_client;

		/// Exists while the link does.
		std::unique_ptr<BusLink> m_route;
	};
}

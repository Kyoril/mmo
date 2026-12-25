// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_route.h"

#include "game_protocol/node_ticket.h"
#include "realm_link/link_session.h"

#include <optional>
#include <vector>

namespace mmo
{
	/// Another worker, as the hub announces it.
	struct KnownPeer
	{
		WorkerId worker = 0;
		String address;
		uint16 port = 0;

		/// Known to these two workers and the hub only.
		game::NodeKey secret{};

		bool operator==(const KnownPeer& other) const = default;
	};

	/// Carries the messages of the bus over the link between hub and worker.
	class BusLink final : public IBusRoute
	{
	public:
		/// What the packets between hub and worker contain.
		enum Content : uint8
		{
			/// A message of the bus.
			Message,

			/// From the hub: all the other workers.
			Peers
		};

		/// Hub and worker cannot do without each other, so they are held for the full time, whatever happened.
		static constexpr LinkHoldTimes HoldTimes{ constants::OneSecond * 30, constants::OneSecond * 30 };

	public:
		/// @param session Has to outlive this object.
		explicit BusLink(LinkSession& session);

		/// @copydoc IBusRoute::Send
		void Send(const RemoteMessage& message) override;

		/// Sends a worker all the others.
		static void SendPeers(LinkSession& session, const std::vector<KnownPeer>& peers);

		/// Reads what SendPeers sent.
		[[nodiscard]] static std::optional<std::vector<KnownPeer>> ReadPeers(auth::IncomingPacket& packet);

	private:
		LinkSession& m_session;
	};
}

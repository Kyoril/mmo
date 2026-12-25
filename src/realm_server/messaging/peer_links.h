// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "message_bus.h"

#include "auth_protocol/auth_server.h"
#include "base/non_copyable.h"
#include "game_protocol/node_ticket.h"

#include <functional>
#include <map>
#include <memory>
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

	/// The links of a worker to all other workers. The one with the higher number connects. Nothing is held back while a
	/// link is interrupted: messages are dropped then, and requests end without an answer.
	///
	/// Main thread only.
	class PeerLinks final : public NonCopyable
	{
	public:
		/// Listens at once, so that the port is known before the login at the hub. Throws BindFailedException if it is taken.
		/// @param bus Has to have its number as a worker before SetPeers.
		/// @param now Gets the current time.
		PeerLinks(asio::io_service& io, MessageBus& bus, std::function<GameTime()> now, uint16 port, const asio::ip::address& bindAddress);

		~PeerLinks() override;

	public:
		/// Gets the port, for one that was given port 0.
		[[nodiscard]] uint16 GetPort() const { return m_server.GetPort(); }

		/// These are all the other workers now.
		void SetPeers(const std::vector<KnownPeer>& peers);

		/// Checks the links and builds them again. To be called several times a second.
		void Update();

		/// Closes everything.
		void Stop();

	private:
		class Link;

		struct Peer
		{
			KnownPeer known;

			/// The link that is used, or nullptr.
			std::shared_ptr<Link> link;

			/// The own attempt to connect, or nullptr.
			std::shared_ptr<Link> attempt;
			GameTime lastAttempt = 0;
		};

	private:
		void Connect(Peer& peer);

		/// Both sides have proven the secret.
		void OnLinked(const std::shared_ptr<Link>& link);

		/// Forgets a connection that is closed, or closes it.
		void Remove(const std::shared_ptr<Link>& link);

		/// Gets a peer, or nullptr if it is not known.
		[[nodiscard]] Peer* FindPeer(WorkerId worker);

	private:
		asio::io_service& m_io;
		MessageBus& m_bus;
		std::function<GameTime()> m_now;
		auth::Server m_server;
		std::map<WorkerId, Peer> m_peers;

		/// Every connection, also those that are not linked yet.
		std::map<Link*, std::shared_ptr<Link>> m_links;
	};
}

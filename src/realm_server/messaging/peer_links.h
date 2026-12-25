// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_link.h"
#include "message_bus.h"

#include "base/non_copyable.h"
#include "realm_link/link_port.h"

#include <functional>
#include <map>
#include <memory>
#include <vector>

namespace mmo
{
	/// The links of a worker to all other workers. The one with the higher number connects. Nothing is held back while a
	/// link is interrupted: messages are dropped then, and requests end without an answer.
	///
	/// Main thread only.
	class PeerLinks final : public NonCopyable
	{
	public:
		/// @param bus Has to have its number as a worker before SetPeers.
		/// @param port Where the other workers connect. Has to outlive this object.
		/// @param now Gets the current time.
		explicit PeerLinks(asio::io_service& io, MessageBus& bus, LinkPort& port, std::function<GameTime()> now);

		~PeerLinks() override;

	public:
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
		LinkPort& m_port;
		std::function<GameTime()> m_now;
		std::map<WorkerId, Peer> m_peers;

		/// Every connection, also those that are not linked yet.
		std::map<Link*, std::shared_ptr<Link>> m_links;
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "link_proof.h"

#include "auth_protocol/auth_connector.h"

#include <functional>
#include <memory>

namespace mmo
{
	/// One side of the link between a world node and a worker, which know each other through the hub. The node connects. The
	/// link exists from the moment the hub announces the other side: what is sent before there is a connection waits.
	///
	/// Main thread only.
	class LinkPair final : public NonCopyable
	{
	public:
		/// The two ends and what the hub says about them.
		struct Settings
		{
			LinkKind ownKind = LinkKind::Worker;
			uint64 ownNumber = 0;
			uint64 otherNumber = 0;

			/// The number of the link. The hub gives a new one when it was given up.
			uint64 link = 0;
			game::NodeKey secret{};
			LinkHoldTimes hold;
		};

		/// @param now Gets the current time.
		/// @param received Takes the packets of the other side, each one once and in order.
		explicit LinkPair(std::function<GameTime()> now, const Settings& settings, LinkSession::Received received);

		~LinkPair() override;

	public:
		/// Connects, and goes on trying. Only for the side that connects.
		void Connect(asio::io_service& io, const String& address, uint16 port);

		/// Takes a connection of the other side, whose hello has arrived.
		[[nodiscard]] PacketParseResult Accept(std::shared_ptr<LinkConnection> connection, const LinkHello& hello);

		/// Gets the numbers and the secret.
		[[nodiscard]] const Settings& GetSettings() const { return m_settings; }

		/// Gets the link.
		[[nodiscard]] LinkSession& GetSession() const { return *m_session; }

		/// Whether there is a connection now.
		[[nodiscard]] bool IsConnected() const;

		/// Checks the connection and builds it again. To be called several times a second.
		/// @returns false if the other side is given up. The link is of no more use then.
		[[nodiscard]] bool Update();

		/// Tells the other side that the link ends on purpose, and closes it.
		void Leave();

	private:
		class Attempt;

		void StartAttempt();

		/// Both sides have proven the secret and said what they have.
		void OnProven(Attempt& attempt, uint64 lastReceived);
		void OnClosed(Attempt& attempt, LinkEnd end);
		void Drop(Attempt& attempt, LinkEnd end);

	private:
		std::function<GameTime()> m_now;
		Settings m_settings;

		/// Kept by whoever handles a packet of it as well.
		std::shared_ptr<LinkSession> m_session;

		asio::io_service* m_io = nullptr;
		String m_address;
		uint16 m_port = 0;
		GameTime m_lastAttempt = 0;

		/// The connection that is used, or nullptr.
		std::shared_ptr<Attempt> m_current;

		/// A connection whose proof is not complete, or nullptr.
		std::shared_ptr<Attempt> m_attempt;
	};
}

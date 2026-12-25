// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_route.h"
#include "message_channel.h"

#include "auth_protocol/auth_connection.h"
#include "base/clock.h"
#include "base/constants.h"
#include "base/non_copyable.h"

#include <functional>
#include <memory>

namespace mmo
{
	/// A connection of a link, in either direction.
	using LinkConnection = AbstractConnection<auth::Protocol>;

	/// One side of the link between two processes that are logged in with each other. It outlives its connection:
	/// what is sent while there is none, or was on its way, is sent again over the next one.
	///
	/// Main thread only.
	class LinkSession final : public IBusRoute, public NonCopyable
	{
	public:
		/// How long the other side waits at most until it learns what has arrived.
		static constexpr GameTime ConfirmInterval = constants::OneSecond;

		/// After this time without anything to confirm there is a sign of life.
		static constexpr GameTime SignOfLifeInterval = constants::OneSecond * 5;

		/// A connection without any sign of life for this long is dead.
		static constexpr GameTime SilenceLimit = constants::OneSecond * 15;

	public:
		/// @param now Gets the current time.
		/// @param received Takes the messages from the other side, each one once and in order.
		explicit LinkSession(std::function<GameTime()> now, std::function<void(RemoteMessage message)> received);

	public:
		/// Sends a message, now or as soon as there is a connection.
		void Send(const RemoteMessage& message) override;

		/// Uses a new connection, whose login is done, and repeats what the other side does not have.
		/// @param lastReceived The number of the last message the other side has.
		/// @returns false if the other side has something that was never sent. The link is broken then.
		[[nodiscard]] bool Attach(std::shared_ptr<LinkConnection> connection, uint64 lastReceived);

		/// The connection is gone.
		void Detach();

		/// Gets the number of the last message from the other side.
		[[nodiscard]] uint64 GetLastReceived() const { return m_channel.GetLastReceived(); }

		/// Handles a packet of the current connection.
		[[nodiscard]] PacketParseResult HandlePacket(auth::IncomingPacket& packet);

		/// Confirms what has arrived. To be called several times a second.
		/// @returns false if the connection is dead and has to be closed.
		[[nodiscard]] bool Update();

		/// Whether to give the other side up.
		[[nodiscard]] bool IsLost() const { return m_channel.IsLost(m_now()); }

	private:
		[[nodiscard]] PacketParseResult OnMessage(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnConfirm(auth::IncomingPacket& packet);
		void SendMessagePacket(uint64 number, const std::vector<char>& message) const;

	private:
		std::function<GameTime()> m_now;
		std::function<void(RemoteMessage message)> m_received;
		MessageChannel m_channel;

		/// nullptr while there is none.
		std::shared_ptr<LinkConnection> m_connection;
		GameTime m_lastHeard = 0;
		GameTime m_lastConfirmSent = 0;
		uint64 m_confirmed = 0;
	};
}

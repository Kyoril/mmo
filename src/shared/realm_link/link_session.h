// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "message_channel.h"

#include "auth_protocol/auth_connection.h"
#include "auth_protocol/auth_protocol.h"
#include "base/clock.h"
#include "base/constants.h"
#include "base/non_copyable.h"
#include "binary_io/vector_sink.h"

#include <functional>
#include <memory>
#include <vector>

namespace mmo
{
	/// A connection of a link, in either direction.
	using LinkConnection = AbstractConnection<auth::Protocol>;

	/// How a connection of a link ended.
	enum class LinkEnd : uint8
	{
		/// No sign of life for too long. The network may be broken.
		Silent,

		/// It was closed. The process at the other end may be gone.
		Closed
	};

	/// How long the other side may be away until it is given up.
	struct LinkHoldTimes
	{
		GameTime silent = constants::OneSecond * 30;
		GameTime closed = constants::OneSecond * 5;
	};

	/// One side of the link between two processes that are logged in with each other. It outlives its connection:
	/// what is sent while there is none, or was on its way, is sent again over the next one.
	///
	/// Main thread only.
	class LinkSession final : public NonCopyable
	{
	public:
		/// Takes a packet from the other side. It may destroy the session. Anything else than Pass means that the
		/// packet makes no sense; it is dropped then.
		using Received = std::function<PacketParseResult(auth::IncomingPacket& content)>;

		/// How long the other side waits at most until it learns what has arrived.
		static constexpr GameTime ConfirmInterval = constants::OneSecond;

		/// After this time without anything to confirm there is a sign of life.
		static constexpr GameTime SignOfLifeInterval = constants::OneSecond * 5;

		/// A connection without any sign of life for this long is dead.
		static constexpr GameTime SilenceLimit = constants::OneSecond * 15;

		/// How large one packet may be. The other side would refuse a larger one, again and again.
		static constexpr size_t MaxContentSize = 9 * 1024 * 1024;

	public:
		/// @param now Gets the current time.
		/// @param received Takes the packets from the other side, each one once and in order.
		explicit LinkSession(std::function<GameTime()> now, LinkHoldTimes hold, Received received);

	public:
		/// Sends a packet, now or as soon as there is a connection.
		/// @param generator Writes it, as for AbstractConnection::sendSinglePacket.
		/// @param flush false if more follows at once and Flush is called then.
		template<class F>
		void SendPacket(F generator, const bool flush = true)
		{
			std::vector<char> content;
			io::VectorSink sink{ content };
			auth::OutgoingPacket packet{ sink };
			generator(packet);
			Send(std::move(content), flush);
		}

		/// Sends what was held back by SendPacket.
		void Flush() const;

		/// Uses a new connection, whose login is done, and repeats what the other side does not have.
		/// @param lastReceived The number of the last packet the other side has.
		/// @returns false if the other side has something that was never sent. The link is broken then.
		[[nodiscard]] bool Attach(std::shared_ptr<LinkConnection> connection, uint64 lastReceived);

		/// Whether there is a connection now.
		[[nodiscard]] bool IsConnected() const { return m_connection != nullptr; }

		/// The connection is gone.
		void Detach(LinkEnd end);

		/// Gets the number of the last packet from the other side.
		[[nodiscard]] uint64 GetLastReceived() const { return m_channel.GetLastReceived(); }

		/// Whether the other side has confirmed everything.
		[[nodiscard]] bool IsConfirmed() const { return m_channel.IsConfirmed(); }

		/// Handles a packet of the current connection. The session may be gone afterwards.
		[[nodiscard]] PacketParseResult HandlePacket(auth::IncomingPacket& packet);

		/// Confirms what has arrived. To be called several times a second.
		/// @returns false if the connection is dead and has to be closed.
		[[nodiscard]] bool Update();

		/// Tells the other side that this one ends the link, so that it does not wait. Nothing may be sent afterwards.
		void SayGoodbye() const;

		/// Whether the other side has ended the link on purpose.
		[[nodiscard]] bool HasLeft() const { return m_hasLeft; }

		/// Whether to give the other side up.
		[[nodiscard]] bool IsLost() const { return m_hasLeft || m_channel.IsLost(m_now()); }

	private:
		void Send(std::vector<char> content, bool flush);
		[[nodiscard]] PacketParseResult OnMessage(auth::IncomingPacket& packet);
		[[nodiscard]] PacketParseResult OnConfirm(auth::IncomingPacket& packet);
		void SendContent(uint64 number, const std::vector<char>& content, bool flush) const;

	private:
		std::function<GameTime()> m_now;
		LinkHoldTimes m_hold;
		Received m_received;
		MessageChannel m_channel;

		/// nullptr while there is none.
		std::shared_ptr<LinkConnection> m_connection;
		GameTime m_lastHeard = 0;
		GameTime m_lastConfirmSent = 0;
		uint64 m_confirmed = 0;
		bool m_hasLeft = false;
	};
}

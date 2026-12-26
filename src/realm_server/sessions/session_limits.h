// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/packet_budget.h"
#include "base/typedefs.h"
#include "game_protocol/game_protocol.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <vector>

namespace mmo
{
	/// What happens to a packet of a client.
	enum class PacketVerdict : uint8
	{
		/// It is handled.
		Accept,

		/// It is ignored, because the client asks for this kind of thing too often.
		Ignore,

		/// The client sends so much that it is disconnected.
		Disconnect
	};

	/// Limits what one client may ask of the realm. All players share the thread, the database queues and the
	/// chat of the realm, so a single client must not be able to fill them.
	///
	/// The limits are far above what the official client does: entering a crowded place makes it ask for a few
	/// hundred names and items at once.
	class ClientRequestLimiter final
	{
	public:
		explicit ClientRequestLimiter(const GameTime now)
			: m_packets(300, 5000, now)
			, m_databaseRequests(10, 100, now)
			, m_chatMessages(5, 25, now)
		{
		}

		/// Counts a packet and decides about it.
		/// @param packetId The op code.
		/// @param now Time of the server.
		PacketVerdict Check(const uint16 packetId, const GameTime now)
		{
			if (!m_packets.Spend(now))
			{
				return PacketVerdict::Disconnect;
			}

			switch (packetId)
			{
			case game::client_realm_packet::CharEnum:
			case game::client_realm_packet::CreateChar:
			case game::client_realm_packet::DeleteChar:
			case game::client_realm_packet::CheckCharacterName:
			case game::client_realm_packet::SetCharacterOrder:
			case game::client_realm_packet::MailListRequest:
			case game::client_realm_packet::MailDelete:
			case game::client_realm_packet::MailMarkRead:
				return m_databaseRequests.Spend(now) ? PacketVerdict::Accept : PacketVerdict::Ignore;

			case game::client_realm_packet::ChatMessage:
				return m_chatMessages.Spend(now) ? PacketVerdict::Accept : PacketVerdict::Ignore;

			default:
				return PacketVerdict::Accept;
			}
		}

	private:
		PacketBudget m_packets;

		/// Requests that always go to the database.
		PacketBudget m_databaseRequests;

		PacketBudget m_chatMessages;
	};

	/// Keeps a notice from filling the chat of a player who tries the same thing again and again.
	class NoticeInterval final
	{
	public:
		explicit NoticeInterval(const GameTime interval)
			: m_interval(interval)
		{
		}

		/// Whether the notice is to be sent now. If so, the interval starts again.
		[[nodiscard]] bool IsDue(const GameTime now)
		{
			if (m_last && now < *m_last + m_interval)
			{
				return false;
			}
			m_last = now;
			return true;
		}

	private:
		GameTime m_interval;
		std::optional<GameTime> m_last;
	};

	/// Makes sure that connections the realm has closed really go away. Closing waits until everything queued
	/// has been sent, and a client that no longer reads can delay that forever.
	/// @tparam C Type of the connection, needs Abort().
	template<class C>
	class ClosingConnections final
	{
	public:
		/// How long a client has to take what is still queued for it, e.g. the reason for the disconnect.
		static constexpr GameTime TimeoutMs = 10'000;

		/// Watches a connection that was just closed. Does not keep it alive.
		void Add(const std::shared_ptr<C>& connection, const GameTime now)
		{
			m_connections.push_back({ connection, now + TimeoutMs });
		}

		/// Cuts the connections whose time is over. Call this regularly.
		void Sweep(const GameTime now)
		{
			std::erase_if(m_connections, [now](const Entry& entry)
			{
				const std::shared_ptr<C> connection = entry.connection.lock();
				if (!connection)
				{
					return true;
				}

				if (now < entry.deadline)
				{
					return false;
				}

				connection->Abort();
				return true;
			});
		}

		/// Gets how many connections are watched.
		[[nodiscard]] size_t GetCount() const { return m_connections.size(); }

	private:
		struct Entry
		{
			std::weak_ptr<C> connection;
			GameTime deadline;
		};

		std::vector<Entry> m_connections;
	};
}

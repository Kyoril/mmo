// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_session.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	LinkSession::LinkSession(std::function<GameTime()> now, const LinkHoldTimes hold, Received received)
		: m_now(std::move(now))
		, m_hold(hold)
		, m_received(std::move(received))
	{
	}

	void LinkSession::Send(std::vector<char> content, const bool flush)
	{
		if (content.size() > MaxContentSize)
		{
			ELOG("A packet for another process of the realm was dropped: " << content.size() << " bytes are too much");
			return;
		}

		if (m_connection)
		{
			SendContent(m_channel.GetLastSent() + 1, content, flush);
		}
		m_channel.Add(std::move(content));
	}

	void LinkSession::Flush() const
	{
		if (m_connection)
		{
			m_connection->flush();
		}
	}

	bool LinkSession::Attach(std::shared_ptr<LinkConnection> connection, const uint64 lastReceived)
	{
		if (!m_channel.Confirm(lastReceived))
		{
			return false;
		}

		m_connection = std::move(connection);
		m_channel.OnConnected();
		m_lastHeard = m_now();
		m_lastConfirmSent = m_lastHeard;
		m_confirmed = m_channel.GetLastReceived();
		m_channel.ForEachHeld([this](const uint64 number, const std::vector<char>& content) { SendContent(number, content, false); });
		m_connection->flush();
		return true;
	}

	void LinkSession::Detach(const LinkEnd end)
	{
		m_connection.reset();
		m_channel.OnDisconnected(m_now(), end == LinkEnd::Silent ? m_hold.silent : m_hold.closed);
	}

	PacketParseResult LinkSession::HandlePacket(auth::IncomingPacket& packet)
	{
		m_lastHeard = m_now();
		switch (packet.GetId())
		{
		case auth::realm_link_packet::Message:
			return OnMessage(packet);
		case auth::realm_link_packet::Confirm:
			return OnConfirm(packet);
		case auth::realm_link_packet::Goodbye:
			m_hasLeft = true;
			return PacketParseResult::Pass;
		default:
			WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " on a link between processes of the realm");
			return PacketParseResult::Disconnect;
		}
	}

	bool LinkSession::Update()
	{
		if (!m_connection)
		{
			return true;
		}

		const GameTime now = m_now();
		if (now >= m_lastHeard + SilenceLimit)
		{
			return false;
		}

		const uint64 lastReceived = m_channel.GetLastReceived();
		if (now >= m_lastConfirmSent + (lastReceived != m_confirmed ? ConfirmInterval : SignOfLifeInterval))
		{
			m_lastConfirmSent = now;
			m_confirmed = lastReceived;
			m_connection->sendSinglePacket([lastReceived](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::Confirm);
				packet << io::write<uint64>(lastReceived);
				packet.Finish();
			});
		}
		return true;
	}

	void LinkSession::SayGoodbye() const
	{
		if (m_connection)
		{
			m_connection->sendSinglePacket([](auth::OutgoingPacket& packet)
			{
				packet.Start(auth::realm_link_packet::Goodbye);
				packet.Finish();
			});
		}
	}

	PacketParseResult LinkSession::OnMessage(auth::IncomingPacket& packet)
	{
		uint64 number = 0;
		if (!(packet >> io::read<uint64>(number)))
		{
			return PacketParseResult::Disconnect;
		}

		const std::optional<bool> isNew = m_channel.Receive(number);
		if (!isNew)
		{
			ELOG("Packet " << number << " arrived after " << m_channel.GetLastReceived() << " on a link between processes of the realm, connecting again");
			return PacketParseResult::Disconnect;
		}
		if (!*isNew)
		{
			return PacketParseResult::Pass;
		}

		// What is wrong here would be the same the next time, so it counts as received.
		const io::MemorySource& body = *static_cast<const io::MemorySource*>(packet.getSource());
		io::MemorySource source{ body.getPosition(), body.getEnd() };
		auth::IncomingPacket content;
		if (auth::IncomingPacket::Start(content, source) != receive_state::Complete)
		{
			ELOG("Packet " << number << " on a link between processes of the realm was dropped: it is incomplete");
			return PacketParseResult::Pass;
		}

		// No member after this line, the receiver may have destroyed the session.
		if (m_received(content) != PacketParseResult::Pass)
		{
			ELOG("Packet " << number << " (" << static_cast<uint32>(content.GetId()) << ") on a link between processes of the realm was dropped: it makes no sense");
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult LinkSession::OnConfirm(auth::IncomingPacket& packet)
	{
		uint64 number = 0;
		if (!(packet >> io::read<uint64>(number)) || !m_channel.Confirm(number))
		{
			ELOG("Invalid confirmation on a link between processes of the realm, connecting again");
			return PacketParseResult::Disconnect;
		}
		return PacketParseResult::Pass;
	}

	void LinkSession::SendContent(const uint64 number, const std::vector<char>& content, const bool flush) const
	{
		m_connection->sendSinglePacket([number, &content](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::Message);
			packet << io::write<uint64>(number);
			// In one piece: the ranges of the library go byte by byte.
			packet.Sink().Write(content.data(), content.size());
			packet.Finish();
		}, flush);
	}
}

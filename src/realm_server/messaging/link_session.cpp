// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "link_session.h"

#include "auth_protocol/auth_protocol.h"
#include "binary_io/vector_sink.h"
#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	LinkSession::LinkSession(std::function<GameTime()> now, std::function<void(RemoteMessage message)> received)
		: m_now(std::move(now))
		, m_received(std::move(received))
	{
	}

	void LinkSession::Send(const RemoteMessage& message)
	{
		if (message.payload.size() > RemoteMessage::MaxPayloadSize)
		{
			// The other side would refuse it, again and again.
			ELOG("Message " << static_cast<uint16>(message.id) << " from " << message.sender << " was dropped: " << message.payload.size() << " bytes are too much");
			return;
		}

		std::vector<char> content;
		content.reserve(message.payload.size() + 32);
		io::VectorSink sink{ content };
		io::Writer writer{ sink };
		message.Write(writer);

		if (m_connection)
		{
			SendMessagePacket(m_channel.GetLastSent() + 1, content);
		}
		m_channel.Add(std::move(content));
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
		m_channel.ForEachHeld([this](const uint64 number, const std::vector<char>& message) { SendMessagePacket(number, message); });
		return true;
	}

	void LinkSession::Detach()
	{
		m_connection.reset();
		m_channel.OnDisconnected(m_now());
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
		default:
			WLOG("Unexpected packet " << static_cast<uint32>(packet.GetId()) << " on a link between realm processes");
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
			ELOG("Message " << number << " arrived after " << m_channel.GetLastReceived() << " on a link between realm processes, connecting again");
			return PacketParseResult::Disconnect;
		}
		if (!*isNew)
		{
			return PacketParseResult::Pass;
		}

		RemoteMessage message;
		if (!message.Read(packet))
		{
			// It would be the same the next time, so it counts as received.
			ELOG("Message " << number << " on a link between realm processes was dropped: it could not be read");
			return PacketParseResult::Pass;
		}

		m_received(std::move(message));
		return PacketParseResult::Pass;
	}

	PacketParseResult LinkSession::OnConfirm(auth::IncomingPacket& packet)
	{
		uint64 number = 0;
		if (!(packet >> io::read<uint64>(number)) || !m_channel.Confirm(number))
		{
			ELOG("Invalid confirmation on a link between realm processes, connecting again");
			return PacketParseResult::Disconnect;
		}
		return PacketParseResult::Pass;
	}

	void LinkSession::SendMessagePacket(const uint64 number, const std::vector<char>& message) const
	{
		m_connection->sendSinglePacket([number, &message](auth::OutgoingPacket& packet)
		{
			packet.Start(auth::realm_link_packet::Message);
			packet << io::write<uint64>(number);
			packet.Sink().Write(message.data(), message.size());
			packet.Finish();
		});
	}
}

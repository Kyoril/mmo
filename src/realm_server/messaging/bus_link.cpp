// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "bus_link.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	BusLink::BusLink(std::function<GameTime()> now, std::function<void(RemoteMessage message)> received)
		: m_received(std::move(received))
		, m_session(std::move(now), HoldTimes, [this](auth::IncomingPacket& content)
		{
			RemoteMessage message;
			if (!message.Read(content))
			{
				return PacketParseResult::Disconnect;
			}
			m_received(std::move(message));
			return PacketParseResult::Pass;
		})
	{
	}

	void BusLink::Send(const RemoteMessage& message)
	{
		if (message.payload.size() > RemoteMessage::MaxPayloadSize)
		{
			ELOG("Message " << static_cast<uint16>(message.id) << " from " << message.sender << " was dropped: " << message.payload.size() << " bytes are too much");
			return;
		}

		m_session.SendPacket([&message](auth::OutgoingPacket& packet)
		{
			packet.Start(0);
			message.Write(packet);
			packet.Finish();
		});
	}
}

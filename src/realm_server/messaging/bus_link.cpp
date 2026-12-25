// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "bus_link.h"

#include "log/default_log_levels.h"

namespace mmo
{
	BusLink::BusLink(LinkSession& session)
		: m_session(session)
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
			packet.Start(Message);
			message.Write(packet);
			packet.Finish();
		});
	}

	void BusLink::SendPeers(LinkSession& session, const std::vector<KnownPeer>& peers)
	{
		session.SendPacket([&peers](auth::OutgoingPacket& packet)
		{
			packet.Start(Peers);
			packet << io::write<uint16>(static_cast<uint16>(peers.size()));
			for (const KnownPeer& peer : peers)
			{
				packet
					<< io::write<uint16>(peer.worker)
					<< io::write_dynamic_range<uint8>(peer.address)
					<< io::write<uint16>(peer.port)
					<< io::write_range(peer.secret);
			}
			packet.Finish();
		});
	}

	std::optional<std::vector<KnownPeer>> BusLink::ReadPeers(auth::IncomingPacket& packet)
	{
		uint16 count = 0;
		if (!(packet >> io::read<uint16>(count)))
		{
			return std::nullopt;
		}

		std::vector<KnownPeer> peers(count);
		for (KnownPeer& peer : peers)
		{
			if (!(packet
				>> io::read<uint16>(peer.worker)
				>> io::read_container<uint8>(peer.address)
				>> io::read<uint16>(peer.port)
				>> io::read_range(peer.secret)))
			{
				return std::nullopt;
			}
		}
		return peers;
	}
}

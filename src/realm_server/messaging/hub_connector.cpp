// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_connector.h"

#include "hub_messages.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	HubConnector::HubConnector(asio::io_service& io, MessageBus& bus, std::function<GameTime()> now)
		: m_bus(bus)
		, m_client(io, std::move(now), LinkKind::Worker, BusLink::WorkerHoldTimes, LinkClient::ReconnectInterval, [this](auth::IncomingPacket& packet) { return OnReceived(packet); })
	{
		m_client.ready.connect([this](const uint64 number)
		{
			const auto worker = static_cast<WorkerId>(number);
			AddRoute(worker);
			m_bus.Handle<ServicesOpen>(m_bus.GetWorker(), [&bus = m_bus](Endpoint, const ServicesOpen&) { bus.SetServicesOpen(true); });
			ready(worker);
		});
		m_client.adopted.connect([this](const uint64 number)
		{
			const auto worker = static_cast<WorkerId>(number);
			AddRoute(worker);
			adopted(worker);
		});
		m_client.lost.connect([this]()
		{
			RemoveRoute();
			hubLost();
		});
		m_client.replaced.connect([this]()
		{
			// What the players do here is unknown to the services now, so this worker must not come back as if nothing had happened.
			Stop();
			hubReplaced();
		});
	}

	HubConnector::~HubConnector()
	{
		Stop();
	}

	void HubConnector::Login(const String& address, const uint16 port, const String& name, const SHA1Hash& passwordHash, const String& publicPeerAddress, const uint16 peerPort)
	{
		m_client.Login(address, port, name, passwordHash, publicPeerAddress, peerPort);
	}

	void HubConnector::Stop()
	{
		RemoveRoute();
		m_client.Stop();
	}

	void HubConnector::AddRoute(const WorkerId self)
	{
		m_route = std::make_unique<BusLink>(*m_client.GetSession());
		m_bus.SetWorker(self);
		m_bus.SetHubRoute(*m_route);
	}

	void HubConnector::RemoveRoute()
	{
		if (m_route)
		{
			m_bus.RemoveHubRoute();
			m_route.reset();
		}
	}

	PacketParseResult HubConnector::OnReceived(auth::IncomingPacket& packet) const
	{
		if (packet.GetId() == BusLink::Peers)
		{
			const std::optional<std::vector<KnownPeer>> peers = BusLink::ReadPeers(packet);
			if (!peers)
			{
				return PacketParseResult::Disconnect;
			}
			peersChanged(*peers);
			return PacketParseResult::Pass;
		}

		RemoteMessage message;
		if (packet.GetId() != BusLink::Message || !message.Read(packet))
		{
			return PacketParseResult::Disconnect;
		}

		if (message.sender.IsWorker())
		{
			ELOG("The hub sent a message in the name of " << message.sender << ", it was dropped");
			return PacketParseResult::Pass;
		}
		m_bus.Receive(std::move(message));
		return PacketParseResult::Pass;
	}
}

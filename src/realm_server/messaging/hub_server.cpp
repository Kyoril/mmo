// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_server.h"

#include "hub_messages.h"

#include "log/default_log_levels.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace mmo
{
	namespace
	{
		/// Gets where nodes and other workers reach a worker. One that names no address is reached where it comes from.
		const String& GetAddress(const LinkMember& worker)
		{
			return worker.publicAddress.empty() ? worker.remoteAddress : worker.publicAddress;
		}
	}

	HubServer::HubServer(MessageBus& bus, LinkPort& port, CredentialsLookup lookup, std::function<GameTime()> now, NonceGenerator generate, MemberNumbers numbers)
		: m_bus(bus)
		, m_generate(std::move(generate))
		, m_server(port, std::move(lookup), std::move(now), { LinkKind::Worker, BusLink::HubHoldTimes, std::move(numbers), std::numeric_limits<WorkerId>::max() - 1 },
			[this](const uint64 number, auth::IncomingPacket& packet) { return OnReceived(static_cast<WorkerId>(number), packet); })
	{
		m_server.joined.connect([this](const LinkMember& member)
		{
			workerJoined(AddRoute(member));
			OnReady(static_cast<WorkerId>(member.number));
			SendPeers();
		});
		m_server.adopted.connect([this](const LinkMember& member)
		{
			workerAdopted(AddRoute(member));
			OnReady(static_cast<WorkerId>(member.number));
			SendPeers();
		});
		m_server.lost.connect([this](const uint64 number)
		{
			const auto worker = static_cast<WorkerId>(number);
			m_bus.RemoveWorkerRoute(worker);
			m_routes.erase(worker);
			std::erase_if(m_secrets, [worker](const auto& entry) { return entry.first.first == worker || entry.first.second == worker; });
			SendPeers();
			workerLost(worker);
		});
	}

	HubServer::~HubServer()
	{
		// Whoever ends for good has said so before. This may be a start that has failed.
		Stop(false);
	}

	LinkMember HubServer::AddRoute(const LinkMember& member)
	{
		const auto worker = static_cast<WorkerId>(member.number);
		const auto& route = m_routes[worker] = std::make_unique<BusLink>(*m_server.Find(member.number));
		m_bus.AddWorkerRoute(worker, *route);
		LinkMember reached = member;
		reached.publicAddress = GetAddress(member);
		return reached;
	}

	void HubServer::Open()
	{
		m_isOpen = true;
		for (const auto& [worker, route] : m_routes)
		{
			OnReady(worker);
		}
		SendPeers();
	}

	void HubServer::OnReady(const WorkerId worker)
	{
		if (m_isOpen)
		{
			m_bus.Send(Endpoint::Service(ServiceId::Directory), Endpoint::Worker(worker), ServicesOpen{});
		}
	}

	void HubServer::Stop(const bool saysGoodbye)
	{
		for (const auto& [worker, route] : m_routes)
		{
			m_bus.RemoveWorkerRoute(worker);
		}
		m_routes.clear();
		m_server.Stop(saysGoodbye);
	}

	PacketParseResult HubServer::OnReceived(const WorkerId worker, auth::IncomingPacket& packet)
	{
		RemoteMessage message;
		if (packet.GetId() != BusLink::Message || !message.Read(packet))
		{
			return PacketParseResult::Disconnect;
		}

		if (message.sender != Endpoint::Worker(worker))
		{
			ELOG("Worker " << worker << " sent a message in the name of " << message.sender << ", it was dropped");
			return PacketParseResult::Pass;
		}
		m_bus.Receive(std::move(message));
		return PacketParseResult::Pass;
	}

	void HubServer::SendPeers()
	{
		if (!m_isOpen)
		{
			return;
		}

		m_server.ForEach([this](const LinkMember& member, LinkSession& session)
		{
			const auto worker = static_cast<WorkerId>(member.number);
			std::vector<KnownPeer> peers;
			m_server.ForEach([this, worker, &peers](const LinkMember& other, LinkSession&)
			{
				const auto number = static_cast<WorkerId>(other.number);
				if (number == worker)
				{
					return;
				}
				if (const game::NodeKey* const secret = GetSecret(worker, number))
				{
					peers.push_back({ number, GetAddress(other), other.publicPort, *secret });
				}
			});
			BusLink::SendPeers(session, peers);
		});
	}

	const game::NodeKey* HubServer::GetSecret(const WorkerId a, const WorkerId b)
	{
		const std::pair<WorkerId, WorkerId> key = std::minmax(a, b);
		const auto it = m_secrets.find(key);
		if (it != m_secrets.end())
		{
			return &it->second;
		}

		game::NodeKey secret{};
		if (!m_generate(secret))
		{
			ELOG("There is no secure randomness, worker " << a << " and " << b << " are not linked");
			return nullptr;
		}
		return &m_secrets.emplace(key, secret).first->second;
	}
}

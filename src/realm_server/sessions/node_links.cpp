// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "node_links.h"

#include "log/default_log_levels.h"

#include <utility>
#include <vector>

namespace mmo
{
	NodeLinks::NodeLinks(MessageBus& bus, LinkPort& port, std::function<GameTime()> now, CreateSession create)
		: m_bus(bus)
		, m_port(port)
		, m_now(std::move(now))
		, m_create(std::move(create))
	{
		m_bus.Handle<NodeKnown>(m_bus.GetWorker(), [this](Endpoint, const NodeKnown& message) { OnKnown(message); });
		m_bus.Handle<NodeGone>(m_bus.GetWorker(), [this](Endpoint, const NodeGone& message) { Remove(message.node); });
		m_port.OnPeer(LinkKind::Node, [this](const std::shared_ptr<auth::Connection>& connection, auth::IncomingPacket& first)
		{
			LinkHello hello;
			if (!hello.Read(first))
			{
				return PacketParseResult::Disconnect;
			}

			const auto it = m_nodes.find(hello.number);
			if (it == m_nodes.end())
			{
				// It can be faster than the message of the hub, and tries again.
				WLOG("World node " << hello.number << " is not known here yet");
				return PacketParseResult::Disconnect;
			}
			return it->second.pair->Accept(connection, hello);
		});
	}

	NodeLinks::~NodeLinks()
	{
		Stop();
	}

	void NodeLinks::Update()
	{
		std::vector<std::pair<NodeId, uint64>> gone;
		for (const auto& [node, entry] : m_nodes)
		{
			if (!entry.pair->Update())
			{
				gone.emplace_back(node, entry.pair->GetSettings().link);
			}
		}

		for (const auto& [node, link] : gone)
		{
			WLOG("The link to world node " << node << " is given up");

			// First, so that the node has a new link before anybody who was on the way there is placed again.
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Placement), NodeLinkLost{ node, link });
			Remove(node);
		}
	}

	void NodeLinks::Report() const
	{
		WorkerNodes message;
		for (const auto& [node, entry] : m_nodes)
		{
			message.nodes.emplace_back(node, entry.pair->GetSettings().link);
		}
		m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Placement), std::move(message));
	}

	void NodeLinks::Stop()
	{
		if (m_isStopped)
		{
			return;
		}

		m_isStopped = true;
		m_port.OnPeer(LinkKind::Node, nullptr);
		while (!m_nodes.empty())
		{
			m_nodes.begin()->second.pair->Leave();
			Remove(m_nodes.begin()->first);
		}
	}

	void NodeLinks::OnKnown(const NodeKnown& node)
	{
		if (m_isStopped)
		{
			return;
		}

		Remove(node.node);

		LinkPair::Settings settings;
		settings.ownKind = LinkKind::Worker;
		settings.ownNumber = m_bus.GetWorker().GetWorker();
		settings.otherNumber = node.node;
		settings.link = node.link;
		settings.secret = node.secret;
		Node& entry = m_nodes[node.node];
		entry.pair = std::make_unique<LinkPair>(m_now, settings, [this, number = node.node](auth::IncomingPacket& packet)
		{
			// Keeps it alive for the packet.
			const std::shared_ptr<INodeSession> session = m_nodes.at(number).session;
			return session->HandlePacket(packet);
		});
		entry.session = m_create(node, entry.pair->GetSession());
	}

	void NodeLinks::Remove(const NodeId node)
	{
		// Not to be found any more, but still there while the session says that it is lost.
		const auto entry = m_nodes.extract(node);
		if (!entry.empty())
		{
			entry.mapped().session->OnLost();
		}
	}
}

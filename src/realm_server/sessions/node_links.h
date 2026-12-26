// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/message_bus.h"
#include "node_id.h"
#include "nodes/node_messages.h"
#include "realm_link/link_pair.h"
#include "realm_link/link_port.h"

#include <functional>
#include <map>
#include <memory>

namespace mmo
{
	/// What a worker keeps about a world node.
	class INodeSession
	{
	public:
		virtual ~INodeSession() = default;

		/// Handles a packet of the node. Each arrives once, and in order.
		[[nodiscard]] virtual PacketParseResult HandlePacket(auth::IncomingPacket& packet) = 0;

		/// The node is lost, or everything that was on the way to and from it. Called once. The link must not be used afterwards.
		virtual void OnLost() = 0;
	};

	/// The side of a worker: its links to the world nodes the hub announces.
	///
	/// Main thread only.
	class NodeLinks final : public NonCopyable
	{
	public:
		/// Creates what the worker keeps about a node. The link stays until INodeSession::OnLost. What is sent before the node
		/// has connected waits.
		using CreateSession = std::function<std::shared_ptr<INodeSession>(const NodeKnown& node, LinkSession& link)>;

	public:
		/// @param port Where the nodes connect. Has to outlive this object.
		/// @param now Gets the current time.
		explicit NodeLinks(MessageBus& bus, LinkPort& port, std::function<GameTime()> now, CreateSession create);

		~NodeLinks() override;

	public:
		/// Gets how many nodes are known, connected or not.
		[[nodiscard]] size_t GetCount() const { return m_nodes.size(); }

		/// Tells a hub that has taken this worker over which links there are.
		void Report() const;

		/// Checks the links. To be called several times a second.
		void Update();

		/// Ends all links and tells the nodes that it is on purpose.
		void Stop();

	private:
		struct Node
		{
			std::unique_ptr<LinkPair> pair;
			std::shared_ptr<INodeSession> session;
		};

		void OnKnown(const NodeKnown& node);
		void Remove(NodeId node);

	private:
		MessageBus& m_bus;
		LinkPort& m_port;
		std::function<GameTime()> m_now;
		CreateSession m_create;
		std::map<NodeId, Node> m_nodes;
		bool m_isStopped = false;
	};
}

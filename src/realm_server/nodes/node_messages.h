// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game_protocol/node_ticket.h"
#include "messaging/message_bus.h"
#include "node_id.h"

namespace mmo
{
	/// From the placement service to a worker: there is a world node, which connects to it with this secret. Replaces what
	/// the worker knew about the node: what belonged to a link with another number is lost.
	struct NodeKnown
	{
		static constexpr MessageId Id = MessageId::NodeKnown;

		NodeId node = 0;
		uint64 link = 0;
		String name;

		/// Where clients reach the node, or empty if the realm forwards their packets.
		String address;
		uint16 port = 0;

		/// Known to the node, this worker and the hub only.
		game::NodeKey secret{};

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint64>(node) << io::write<uint64>(link) << io::write_dynamic_range<uint8>(name) << io::write_dynamic_range<uint8>(address)
				<< io::write<uint16>(port) << io::write_range(secret);
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			return static_cast<bool>(reader >> io::read<uint64>(node) >> io::read<uint64>(link) >> io::read_container<uint8>(name) >> io::read_container<uint8>(address)
				>> io::read<uint16>(port) >> io::read_range(secret));
		}
	};

	/// From the placement service to a worker: the world node is gone for good, and everybody who was there.
	struct NodeGone
	{
		static constexpr MessageId Id = MessageId::NodeGone;

		NodeId node = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(node); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(node)); }
	};

	/// From a worker to the placement service of a hub that has taken it over: its links to world nodes.
	struct WorkerNodes
	{
		static constexpr MessageId Id = MessageId::WorkerNodes;

		/// The number of the node and that of the link.
		std::vector<std::pair<NodeId, uint64>> nodes;

		void Write(io::Writer& writer) const
		{
			writer << io::write<uint16>(static_cast<uint16>(nodes.size()));
			for (const auto& [node, link] : nodes)
			{
				writer << io::write<uint64>(node) << io::write<uint64>(link);
			}
		}

		[[nodiscard]] bool Read(io::Reader& reader)
		{
			uint16 count = 0;
			reader >> io::read<uint16>(count);
			for (uint16 i = 0; i < count && reader; ++i)
			{
				auto& [node, link] = nodes.emplace_back();
				reader >> io::read<uint64>(node) >> io::read<uint64>(link);
			}
			return static_cast<bool>(reader);
		}
	};

	/// From a worker to the placement service: the link to a world node was given up. Answered with NodeKnown and a new link, if
	/// the node still exists.
	struct NodeLinkLost
	{
		static constexpr MessageId Id = MessageId::NodeLinkLost;

		NodeId node = 0;
		uint64 link = 0;

		void Write(io::Writer& writer) const { writer << io::write<uint64>(node) << io::write<uint64>(link); }
		[[nodiscard]] bool Read(io::Reader& reader) { return static_cast<bool>(reader >> io::read<uint64>(node) >> io::read<uint64>(link)); }
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Payloads of realm_client_packet::GmShardListResult and GmNodeListResult. They are defined together with
// their serializers, so this file is on the protocol fingerprint watch list.

#pragma once

#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"
#include "game/game.h"

#include <vector>

namespace mmo
{
	/// Life of a shard.
	enum class ShardState : uint8
	{
		/// Ordered from a node, which has not confirmed it yet. Players already get places in it.
		Creating,

		Open,

		/// Closes as soon as it is empty and attracts nobody new.
		Draining
	};

	/// Gets the name of a shard state for logs, the console and the REST API.
	[[nodiscard]] inline const char* GetShardStateName(const ShardState state)
	{
		switch (state)
		{
		case ShardState::Creating:
			return "creating";
		case ShardState::Open:
			return "open";
		case ShardState::Draining:
			return "draining";
		}
		return "unknown";
	}

	namespace game
	{
		/// The shards of a realm, as shown to a game master.
		struct ShardListData
		{
			struct Shard
			{
				InstanceId id;
				MapId mapId = 0;
				/// Name of the world node that runs the shard.
				String node;
				ShardState state = ShardState::Creating;
				uint32 players = 0;
				/// Whether clients connect to the world node themselves instead of through the realm.
				bool isDirect = false;
			};

			struct Queue
			{
				MapId mapId = 0;
				/// Characters waiting to enter the map.
				uint32 length = 0;
			};

			/// The world instance the game master is in.
			InstanceId own;
			std::vector<Shard> shards;
			std::vector<Queue> queues;
		};

		/// Writes a GmShardListResult payload: own shard id, uint16 count, then per shard its id,
		/// uint32 map, uint8-length node name, uint8 state, uint32 players and uint8 isDirect, then uint16 count
		/// of (uint32 map, uint32 queue length).
		inline io::Writer& operator<<(io::Writer& writer, const ShardListData& data)
		{
			using mmo::operator<<;
			writer << data.own << io::write<uint16>(static_cast<uint16>(data.shards.size()));
			for (const ShardListData::Shard& shard : data.shards)
			{
				writer
					<< shard.id
					<< io::write<uint32>(shard.mapId)
					<< io::write_dynamic_range<uint8>(shard.node)
					<< io::write<uint8>(static_cast<uint8>(shard.state))
					<< io::write<uint32>(shard.players)
					<< io::write<uint8>(shard.isDirect ? 1 : 0);
			}

			writer << io::write<uint16>(static_cast<uint16>(data.queues.size()));
			for (const ShardListData::Queue& queue : data.queues)
			{
				writer << io::write<uint32>(queue.mapId) << io::write<uint32>(queue.length);
			}
			return writer;
		}

		/// Reads a GmShardListResult payload, replacing the content of @p data.
		inline io::Reader& operator>>(io::Reader& reader, ShardListData& data)
		{
			using mmo::operator>>;
			data.shards.clear();
			data.queues.clear();

			uint16 count = 0;
			if (!(reader >> data.own >> io::read<uint16>(count)))
			{
				return reader;
			}

			for (uint16 i = 0; i < count; ++i)
			{
				ShardListData::Shard shard;
				uint8 state = 0;
				uint8 isDirect = 0;
				if (!(reader
					>> shard.id
					>> io::read<uint32>(shard.mapId)
					>> io::read_container<uint8>(shard.node)
					>> io::read<uint8>(state)
					>> io::read<uint32>(shard.players)
					>> io::read<uint8>(isDirect)))
				{
					return reader;
				}
				shard.state = static_cast<ShardState>(state);
				shard.isDirect = isDirect != 0;
				data.shards.push_back(std::move(shard));
			}

			if (!(reader >> io::read<uint16>(count)))
			{
				return reader;
			}

			for (uint16 i = 0; i < count; ++i)
			{
				ShardListData::Queue queue;
				if (!(reader >> io::read<uint32>(queue.mapId) >> io::read<uint32>(queue.length)))
				{
					return reader;
				}
				data.queues.push_back(queue);
			}
			return reader;
		}

		/// The connected world nodes of a realm, as shown to a game master.
		struct NodeListData
		{
			struct Dungeon
			{
				InstanceId id;
				MapId mapId = 0;
				uint32 players = 0;
			};

			struct Node
			{
				String name;
				bool isRetiring = false;
				uint32 players = 0;
				uint32 capacity = 0;
				uint32 shards = 0;
				/// The dungeon instances whose map the realm knows.
				std::vector<Dungeon> dungeons;
			};

			std::vector<Node> nodes;
		};

		/// Writes a GmNodeListResult payload: uint16 count, then per node its uint8-length name, uint8 isRetiring,
		/// uint32 players, uint32 capacity, uint32 shards and uint16 count of dungeons, each with its
		/// instance id, uint32 map and uint32 players.
		inline io::Writer& operator<<(io::Writer& writer, const NodeListData& data)
		{
			using mmo::operator<<;
			writer << io::write<uint16>(static_cast<uint16>(data.nodes.size()));
			for (const NodeListData::Node& node : data.nodes)
			{
				writer
					<< io::write_dynamic_range<uint8>(node.name)
					<< io::write<uint8>(node.isRetiring ? 1 : 0)
					<< io::write<uint32>(node.players)
					<< io::write<uint32>(node.capacity)
					<< io::write<uint32>(node.shards)
					<< io::write<uint16>(static_cast<uint16>(node.dungeons.size()));
				for (const NodeListData::Dungeon& dungeon : node.dungeons)
				{
					writer << dungeon.id << io::write<uint32>(dungeon.mapId) << io::write<uint32>(dungeon.players);
				}
			}
			return writer;
		}

		/// Reads a GmNodeListResult payload, replacing the content of @p data.
		inline io::Reader& operator>>(io::Reader& reader, NodeListData& data)
		{
			using mmo::operator>>;
			data.nodes.clear();

			uint16 count = 0;
			if (!(reader >> io::read<uint16>(count)))
			{
				return reader;
			}

			for (uint16 i = 0; i < count; ++i)
			{
				NodeListData::Node node;
				uint8 isRetiring = 0;
				uint16 dungeonCount = 0;
				if (!(reader
					>> io::read_container<uint8>(node.name)
					>> io::read<uint8>(isRetiring)
					>> io::read<uint32>(node.players)
					>> io::read<uint32>(node.capacity)
					>> io::read<uint32>(node.shards)
					>> io::read<uint16>(dungeonCount)))
				{
					return reader;
				}
				node.isRetiring = isRetiring != 0;

				for (uint16 j = 0; j < dungeonCount; ++j)
				{
					NodeListData::Dungeon dungeon;
					if (!(reader >> dungeon.id >> io::read<uint32>(dungeon.mapId) >> io::read<uint32>(dungeon.players)))
					{
						return reader;
					}
					node.dungeons.push_back(dungeon);
				}
				data.nodes.push_back(std::move(node));
			}
			return reader;
		}
	}
}

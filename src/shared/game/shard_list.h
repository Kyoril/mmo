// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Payload of realm_client_packet::GmShardListResult. It is defined together with its serializer, so
// this file is on the protocol fingerprint watch list.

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
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cluster_description.h"

#include "shard_service.h"

namespace mmo
{
	ClusterDescription MakeClusterDescription(const ShardService& shards)
	{
		const ClusterInfo cluster = shards.GetDirectory().Describe();
		const ShardLimits& limits = shards.GetLimits();

		ClusterDescription description;
		description.limits = { limits.maxShardsPerMap, limits.softLimit, limits.hardLimit, limits.autoMerge, static_cast<uint32>(limits.closeCountdown / constants::OneSecond) };
		for (const NodeInfo& node : cluster.nodes)
		{
			description.nodes.push_back({ node.id, node.isRetiring, node.players, node.playerCapacity, node.shards, node.instances, node.hostedMaps, node.dungeonPlayers });
		}
		for (const ShardInfo& shard : cluster.shards)
		{
			DescribedShard& described = description.shards.emplace_back();
			described.id = shard.id;
			described.map = shard.mapId;
			described.node = shard.node;
			described.state = static_cast<uint8>(shard.state);
			described.players = shard.players;
			if (const std::optional<GameTime> remaining = shards.GetShardClosingTime(shard.id))
			{
				described.isClosing = 1;
				described.closesIn = static_cast<uint32>(*remaining / constants::OneSecond);
			}
			for (const auto& [locale, players] : shard.languages)
			{
				described.languages.push_back({ static_cast<uint8>(locale), players });
			}
		}
		for (const DungeonInfo& dungeon : cluster.dungeons)
		{
			description.dungeons.push_back({ dungeon.id, dungeon.mapId, dungeon.node, dungeon.players });
		}
		for (const auto& [map, length] : shards.GetQueues())
		{
			description.queues.push_back({ map, length });
		}
		return description;
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cluster_report.h"

#include "services/placement/shard_service.h"

#include "game/shard_list.h"

#include "nlohmann/json.hpp"

#include <utility>

using json = nlohmann::json;

namespace mmo
{
	ClusterReport::ClusterReport(const ShardService& shards, NodeLookup nodes, MapLookup maps, std::function<GameTime()> now)
		: m_shards(shards)
		, m_nodeLookup(std::move(nodes))
		, m_mapLookup(std::move(maps))
		, m_now(std::move(now))
	{
	}

	void ClusterReport::AddRegisteredNode(String name)
	{
		m_registeredNodes.insert(std::move(name));
		Invalidate();
	}

	const String& ClusterReport::Get()
	{
		const GameTime now = m_now();
		if (m_text.empty() || now >= m_builtAt + CacheTime)
		{
			m_text = Build();
			m_builtAt = now;
		}
		return m_text;
	}

	String ClusterReport::Build() const
	{
		const ClusterInfo cluster = m_shards.GetDirectory().Describe();
		const ShardLimits& limits = m_shards.GetLimits();

		// With one shard per map, a shard takes everybody.
		const bool hasLimits = limits.maxShardsPerMap > 1;

		json report;
		report["limits"] = {
			{ "maxShardsPerMap", limits.maxShardsPerMap },
			{ "softLimit", hasLimits ? json(limits.softLimit) : json(nullptr) },
			{ "hardLimit", hasLimits ? json(limits.hardLimit) : json(nullptr) },
			{ "autoMerge", hasLimits && limits.autoMerge },
			{ "closeCountdown", limits.closeCountdown / constants::OneSecond }
		};

		std::set<MapId> mapIds;

		std::map<NodeId, json> instances;
		std::map<NodeId, uint32> known;
		for (const DungeonInfo& dungeon : cluster.dungeons)
		{
			instances[dungeon.node].push_back({ { "id", dungeon.id.to_string() }, { "map", dungeon.mapId }, { "players", dungeon.players } });
			++known[dungeon.node];
			mapIds.insert(dungeon.mapId);
		}

		report["nodes"] = json::array();
		std::set<String> offline = m_registeredNodes;
		for (const NodeInfo& node : cluster.nodes)
		{
			const ClusterNode details = m_nodeLookup(node.id);
			offline.erase(details.name);
			mapIds.insert(node.hostedMaps.begin(), node.hostedMaps.end());

			const auto dungeons = instances.find(node.id);
			const uint32 named = node.shards + known[node.id];
			report["nodes"].push_back({
				{ "id", node.id },
				{ "name", details.name },
				{ "state", node.isRetiring ? "retiring" : "active" },
				{ "direct", details.isDirect },
				{ "players", node.players },
				{ "capacity", node.playerCapacity },
				{ "maps", node.hostedMaps },
				{ "instances", dungeons != instances.end() ? dungeons->second : json::array() },
				{ "unknownInstances", node.instances > named ? node.instances - named : 0 }
			});
		}
		for (const String& name : offline)
		{
			report["nodes"].push_back({ { "name", name }, { "state", "offline" } });
		}

		report["shards"] = json::array();
		for (const ShardInfo& shard : cluster.shards)
		{
			json entry = {
				{ "id", shard.id.to_string() },
				{ "map", shard.mapId },
				{ "node", shard.node },
				{ "state", GetShardStateName(shard.state) },
				{ "players", shard.players },
				{ "languages", json::object() }
			};
			for (const auto& [locale, players] : shard.languages)
			{
				entry["languages"][LocaleCode(locale)] = players;
			}
			if (const std::optional<GameTime> remaining = m_shards.GetShardClosingTime(shard.id))
			{
				entry["closesIn"] = *remaining / constants::OneSecond;
			}
			report["shards"].push_back(std::move(entry));
			mapIds.insert(shard.mapId);
		}

		report["queues"] = json::array();
		for (const auto& [mapId, length] : m_shards.GetQueues())
		{
			report["queues"].push_back({ { "map", mapId }, { "length", length } });
			mapIds.insert(mapId);
		}

		report["maps"] = json::array();
		for (const MapId mapId : mapIds)
		{
			const ClusterMap map = m_mapLookup(mapId);
			report["maps"].push_back({ { "id", mapId }, { "name", map.name }, { "dungeon", map.isDungeon } });
		}

		// Names come from the database and the game data. A broken one must not end the server.
		return report.dump(-1, ' ', false, json::error_handler_t::replace);
	}
}

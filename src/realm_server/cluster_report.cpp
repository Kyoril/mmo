// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cluster_report.h"

#include "services/placement/placement_messages.h"

#include "base/localization.h"
#include "game/shard_list.h"

#include "nlohmann/json.hpp"

#include <utility>

using json = nlohmann::json;

namespace mmo
{
	ClusterReport::ClusterReport(MessageBus& bus, NodeLookup nodes, MapLookup maps, std::function<GameTime()> now)
		: m_bus(bus)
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

	void ClusterReport::RemoveRegisteredNode(const String& name)
	{
		m_registeredNodes.erase(name);
		Invalidate();
	}

	void ClusterReport::Invalidate()
	{
		m_text.clear();
		m_waiting.reset();
	}

	void ClusterReport::Get(Completed completed)
	{
		if (!m_text.empty() && m_now() < m_builtAt + CacheTime)
		{
			completed(&m_text);
			return;
		}

		if (m_waiting)
		{
			m_waiting->push_back(std::move(completed));
			return;
		}

		m_waiting = std::make_shared<std::vector<Completed>>(1, std::move(completed));
		m_bus.Request<DescribeCluster>(Endpoint::Rest(), Endpoint::Service(ServiceId::Placement), {}, [this, waiting = m_waiting](const std::optional<ClusterDescription>& cluster)
		{
			const String text = cluster ? Build(*cluster) : String();
			if (m_waiting == waiting)
			{
				m_waiting.reset();
				m_text = text;
				m_builtAt = m_now();
			}
			for (const Completed& waitingFor : *waiting)
			{
				waitingFor(cluster ? &text : nullptr);
			}
		});
	}

	String ClusterReport::Build(const ClusterDescription& cluster) const
	{
		const DescribedLimits& limits = cluster.limits;

		// With one shard per map, a shard takes everybody.
		const bool hasLimits = limits.maxShardsPerMap > 1;

		json report;
		report["limits"] = {
			{ "maxShardsPerMap", limits.maxShardsPerMap },
			{ "softLimit", hasLimits ? json(limits.softLimit) : json(nullptr) },
			{ "hardLimit", hasLimits ? json(limits.hardLimit) : json(nullptr) },
			{ "autoMerge", hasLimits && limits.isAutoMerging != 0 },
			{ "closeCountdown", limits.closeCountdown }
		};

		std::set<MapId> mapIds;

		std::map<NodeId, json> instances;
		std::map<NodeId, uint32> known;
		for (const ListedDungeon& dungeon : cluster.dungeons)
		{
			instances[dungeon.node].push_back({ { "id", dungeon.id.to_string() }, { "map", dungeon.map }, { "players", dungeon.players } });
			++known[dungeon.node];
			mapIds.insert(dungeon.map);
		}

		report["nodes"] = json::array();
		std::set<String> offline = m_registeredNodes;
		for (const DescribedNode& node : cluster.nodes)
		{
			const ClusterNode details = m_nodeLookup(node.id);
			offline.erase(details.name);
			mapIds.insert(node.maps.begin(), node.maps.end());

			const auto dungeons = instances.find(node.id);
			const uint32 named = node.shards + known[node.id];
			report["nodes"].push_back({
				{ "id", node.id },
				{ "name", details.name },
				{ "state", node.isRetiring != 0 ? "retiring" : "active" },
				{ "direct", details.isDirect },
				{ "players", node.players },
				{ "capacity", node.capacity },
				{ "maps", node.maps },
				{ "instances", dungeons != instances.end() ? dungeons->second : json::array() },
				{ "unknownInstances", node.instances > named ? node.instances - named : 0 }
			});
		}
		for (const String& name : offline)
		{
			report["nodes"].push_back({ { "name", name }, { "state", "offline" } });
		}

		report["shards"] = json::array();
		for (const DescribedShard& shard : cluster.shards)
		{
			json entry = {
				{ "id", shard.id.to_string() },
				{ "map", shard.map },
				{ "node", shard.node },
				{ "state", GetShardStateName(static_cast<ShardState>(shard.state)) },
				{ "players", shard.players },
				{ "languages", json::object() }
			};
			for (const auto& [locale, players] : shard.languages)
			{
				entry["languages"][LocaleCode(static_cast<LocaleIndex>(locale))] = players;
			}
			if (shard.isClosing != 0)
			{
				entry["closesIn"] = shard.closesIn;
			}
			report["shards"].push_back(std::move(entry));
			mapIds.insert(shard.map);
		}

		report["queues"] = json::array();
		for (const auto& [mapId, length] : cluster.queues)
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

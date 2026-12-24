// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "node_id.h"

#include "base/clock.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <functional>
#include <set>

namespace mmo
{
	class ShardService;

	/// What the report needs to know about a connected world node besides its players.
	struct ClusterNode
	{
		String name;

		/// Whether clients connect to the node themselves.
		bool isDirect = false;
	};

	/// What the report needs to know about a map.
	struct ClusterMap
	{
		String name;
		bool isDungeon = false;
	};

	/// The answer to GET /cluster: world nodes, shards, dungeon instances, limits and login queues.
	///
	/// Calculates only when somebody asks, and at most once per CacheTime, however many ask.
	/// Used on the io thread only.
	class ClusterReport final : public NonCopyable
	{
	public:
		/// How long an answer is given again before it is calculated anew.
		static constexpr GameTime CacheTime = constants::OneSecond * 5;

		typedef std::function<ClusterNode(NodeId)> NodeLookup;
		typedef std::function<ClusterMap(uint32 mapId)> MapLookup;

	public:
		explicit ClusterReport(const ShardService& shards, NodeLookup nodes, MapLookup maps, std::function<GameTime()> now);

		/// Makes a node show up as offline while it is not connected.
		/// @param name The name it is registered with in the database.
		void AddRegisteredNode(String name);

		/// Gets the report as JSON.
		[[nodiscard]] const String& Get();

		/// Makes the next Get calculate the report, because an order has changed something.
		void Invalidate() { m_text.clear(); }

	private:
		[[nodiscard]] String Build() const;

	private:
		const ShardService& m_shards;
		NodeLookup m_nodeLookup;
		MapLookup m_mapLookup;
		std::function<GameTime()> m_now;
		std::set<String> m_registeredNodes;

		/// Empty if there is no valid report.
		String m_text;
		GameTime m_builtAt = 0;
	};
}

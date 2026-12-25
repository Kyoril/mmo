// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "node_id.h"

#include "base/clock.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace mmo
{
	class MessageBus;
	struct ClusterDescription;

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
	/// Asks placement only when somebody wants the report, and at most once per CacheTime, however many do.
	/// Used on the io thread only.
	class ClusterReport final : public NonCopyable
	{
	public:
		/// How long an answer is given again before it is calculated anew.
		static constexpr GameTime CacheTime = constants::OneSecond * 5;

		typedef std::function<ClusterNode(NodeId)> NodeLookup;
		typedef std::function<ClusterMap(uint32 mapId)> MapLookup;

		/// Called with the report as JSON, or nullptr if placement did not answer.
		using Completed = std::function<void(const String* report)>;

	public:
		explicit ClusterReport(MessageBus& bus, NodeLookup nodes, MapLookup maps, std::function<GameTime()> now);

		/// Makes a node show up as offline while it is not connected.
		/// @param name The name it is registered with in the database.
		void AddRegisteredNode(String name);

		/// The node is no longer registered. It leaves the report as soon as it is not connected.
		void RemoveRegisteredNode(const String& name);

		/// Gets the report, during the call or later.
		void Get(Completed completed);

		/// Makes the next Get calculate the report, because an order has changed something.
		void Invalidate();

	private:
		[[nodiscard]] String Build(const ClusterDescription& cluster) const;

	private:
		MessageBus& m_bus;
		NodeLookup m_nodeLookup;
		MapLookup m_mapLookup;
		std::function<GameTime()> m_now;
		std::set<String> m_registeredNodes;

		/// Empty if there is no valid report.
		String m_text;
		GameTime m_builtAt = 0;

		/// Who waits for the answer of placement. Empty if nobody has asked, or if the answer will be outdated.
		std::shared_ptr<std::vector<Completed>> m_waiting;
	};
}

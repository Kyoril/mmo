// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "messaging/endpoint.h"
#include "node_id.h"
#include "realm_link/character_stay.h"

#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mmo
{
	/// What a world node keeps of a character because its worker did not confirm it.
	struct NodeStay
	{
		CharacterStay stay;
		NodeId node = 0;

		auto operator<=>(const NodeStay& other) const = default;
	};

	/// Knows which world nodes keep saves of which characters, and whether a node has said so for a link that is given up.
	class KeptCharacters final
	{
	public:
		/// A node and a worker got a new link. The numbers of links only rise.
		void OnLinked(NodeId node, WorkerId worker, uint64 link);

		/// A node has given up a link.
		/// @param characters What it keeps for that worker.
		void OnReport(NodeId node, WorkerId worker, uint64 link, const std::vector<std::pair<uint64, CharacterStay>>& characters);

		/// A node keeps this, from whatever link.
		void Add(uint64 character, const NodeStay& kept) { m_kept[character].insert(kept); }

		/// A node is gone, and with it what it kept.
		void OnNodeLost(NodeId node);

		/// Whether a node has said what it keeps from this link and the ones before, or is gone.
		[[nodiscard]] bool IsSettled(WorkerId worker, NodeId node, uint64 link) const;

		/// Whether all nodes have said what they keep for a worker that gets no more links.
		[[nodiscard]] bool IsSettled(WorkerId worker) const;

		/// Gets who has to write next: what a character did first is written first.
		[[nodiscard]] std::optional<NodeStay> GetNext(uint64 character) const;

		/// A node keeps this no longer.
		void Remove(uint64 character, const NodeStay& kept);

		/// Gets everything that is kept of a character.
		[[nodiscard]] std::vector<NodeStay> Get(uint64 character) const;

	private:
		struct Links
		{
			uint64 current = 0;

			/// Everything up to this one is reported.
			uint64 reported = 0;
		};

	private:
		/// The links that are not reported. A node that is missing has reported everything.
		std::map<WorkerId, std::map<NodeId, Links>> m_open;

		/// By character, never empty.
		std::unordered_map<uint64, std::set<NodeStay>> m_kept;
	};
}

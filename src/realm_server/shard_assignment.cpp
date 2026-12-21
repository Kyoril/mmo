// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_assignment.h"

#include <algorithm>
#include <tuple>

namespace mmo
{
	namespace
	{
		const ShardView* findShard(const std::vector<ShardView>& shards, const InstanceId& id)
		{
			if (id.is_nil())
			{
				return nullptr;
			}

			const auto it = std::find_if(shards.begin(), shards.end(), [&id](const ShardView& shard)
			{
				return shard.id == id;
			});
			return it != shards.end() ? &*it : nullptr;
		}

		bool isBelowLimit(const ShardView& shard, const uint32 limit)
		{
			return !shard.nodeFull && shard.players < limit;
		}

		uint32 socialScore(const ShardView& shard)
		{
			return shard.friends * 2 + shard.guildMates;
		}

		/// Whether a is the better choice for the player than b.
		bool isBetter(const ShardView& a, const ShardView& b)
		{
			if (socialScore(a) != socialScore(b))
			{
				return socialScore(a) > socialScore(b);
			}

			// Compares the shares sameLanguage / players without dividing. An empty shard has none.
			const uint64 shareA = static_cast<uint64>(a.sameLanguage) * std::max<uint32>(b.players, 1);
			const uint64 shareB = static_cast<uint64>(b.sameLanguage) * std::max<uint32>(a.players, 1);
			if (shareA != shareB)
			{
				return shareA > shareB;
			}

			if (a.players != b.players)
			{
				return a.players > b.players;
			}

			return a.id < b.id;
		}

		bool isLessFull(const ShardView& a, const ShardView& b)
		{
			return a.players != b.players ? a.players < b.players : a.id < b.id;
		}

		/// Finds the first shard in the given order among those that match.
		template <class Match, class Order>
		const ShardView* selectShard(const std::vector<ShardView>& shards, Match match, Order order)
		{
			const ShardView* selected = nullptr;
			for (const ShardView& shard : shards)
			{
				if (match(shard) && (!selected || order(shard, *selected)))
				{
					selected = &shard;
				}
			}
			return selected;
		}

		/// The rules shared by logins and characters in the game. WorldFull if no place is below
		/// the limits.
		LoginPlan planWithinLimits(const AssignmentInput& input)
		{
			const ShardLimits& limits = input.limits;
			const auto isActive = [](const ShardView& shard) { return shard.state != ShardState::Draining; };
			const auto activeCount = static_cast<uint32>(std::count_if(input.shards.begin(), input.shards.end(), isActive));
			const bool single = limits.maxShardsPerMap <= 1;

			if (single)
			{
				if (const ShardView* shard = selectShard(input.shards, isActive, isBetter))
				{
					return JoinShard{ shard->id, AssignmentRule::Single };
				}
			}
			else
			{
				// Also into a closing shard: the group is moved out together later.
				if (const ShardView* shard = findShard(input.shards, input.groupShard); shard && isBelowLimit(*shard, limits.hardLimit))
				{
					return JoinShard{ shard->id, AssignmentRule::Group };
				}

				if (const ShardView* shard = findShard(input.shards, input.lastShard); shard && isActive(*shard) && isBelowLimit(*shard, limits.hardLimit))
				{
					return JoinShard{ shard->id, AssignmentRule::Return };
				}

				const auto hasRoom = [&](const ShardView& shard) { return isActive(shard) && isBelowLimit(shard, limits.softLimit); };
				if (const ShardView* shard = selectShard(input.shards, hasRoom, isBetter))
				{
					return JoinShard{ shard->id, AssignmentRule::Score };
				}
			}

			if (single || activeCount < limits.maxShardsPerMap)
			{
				// The first shard opens wherever the map is hosted: without it nobody could play there.
				const uint32 minFreePlaces = (single || input.shards.empty()) ? 0 : limits.softLimit / 2;
				if (const std::optional<NodeId> node = ChooseNode(input.nodes, minFreePlaces))
				{
					return OpenShard{ *node, AssignmentRule::NewShard };
				}
			}

			const auto takesOverflow = [&](const ShardView& shard) { return isActive(shard) && isBelowLimit(shard, limits.hardLimit); };
			if (const ShardView* shard = selectShard(input.shards, takesOverflow, isLessFull))
			{
				return JoinShard{ shard->id, AssignmentRule::Overflow };
			}

			const bool hosted = !input.shards.empty() ||
				std::any_of(input.nodes.begin(), input.nodes.end(), [](const NodeView& node) { return node.hostsMap; });
			if (!hosted)
			{
				return NoNode{};
			}
			return WorldFull{};
		}
	}

	InGamePlan PlanInGame(const AssignmentInput& input)
	{
		const LoginPlan plan = planWithinLimits(input);
		if (const auto* join = std::get_if<JoinShard>(&plan))
		{
			return *join;
		}
		if (const auto* open = std::get_if<OpenShard>(&plan))
		{
			return *open;
		}

		// Beyond the limits rather than out of the game.
		const auto isActive = [](const ShardView& shard) { return shard.state != ShardState::Draining; };
		const ShardView* shard = selectShard(input.shards, isActive, isLessFull);
		if (!shard)
		{
			shard = selectShard(input.shards, [](const ShardView&) { return true; }, isLessFull);
		}
		if (shard)
		{
			return JoinShard{ shard->id, AssignmentRule::Overflow };
		}

		return NoNode{};
	}

	LoginPlan PlanLogin(const AssignmentInput& input)
	{
		return planWithinLimits(input);
	}

	std::optional<NodeId> ChooseNode(const std::vector<NodeView>& nodes, const uint32 minFreePlaces)
	{
		// Loads this close to the lowest one count as similar.
		constexpr double SimilarLoad = 0.1;
		constexpr double Rounding = 1e-9;

		const auto load = [](const NodeView& node)
		{
			return static_cast<double>(node.players) / static_cast<double>(std::max<uint32>(node.capacity, 1));
		};
		const auto fits = [minFreePlaces](const NodeView& node)
		{
			return node.hostsMap && (minFreePlaces == 0 || static_cast<uint64>(node.players) + minFreePlaces <= node.capacity);
		};

		std::optional<double> lowest;
		for (const NodeView& node : nodes)
		{
			if (fits(node) && (!lowest || load(node) < *lowest))
			{
				lowest = load(node);
			}
		}
		if (!lowest)
		{
			return std::nullopt;
		}

		const NodeView* selected = nullptr;
		for (const NodeView& node : nodes)
		{
			if (!fits(node) || load(node) > *lowest + SimilarLoad + Rounding)
			{
				continue;
			}

			const auto rank = [&load](const NodeView& candidate)
			{
				return std::make_tuple(candidate.hasShardOfMap, candidate.instances, load(candidate), candidate.id);
			};
			if (!selected || rank(node) < rank(*selected))
			{
				selected = &node;
			}
		}
		return selected->id;
	}

	InstanceId FindGroupShard(const uint64 leader, const std::map<uint64, InstanceId>& memberShards)
	{
		if (const auto it = memberShards.find(leader); it != memberShards.end())
		{
			return it->second;
		}

		std::map<InstanceId, uint32> counts;
		for (const auto& [member, shard] : memberShards)
		{
			++counts[shard];
		}

		// The map is sorted by id, so the first maximum is the smallest id.
		const auto most = std::max_element(counts.begin(), counts.end(), [](const auto& a, const auto& b)
		{
			return a.second < b.second;
		});
		return most != counts.end() ? most->first : InstanceId{};
	}

	const char* GetShardStateName(const ShardState state)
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

	const char* GetAssignmentRuleName(const AssignmentRule rule)
	{
		switch (rule)
		{
		case AssignmentRule::Single:
			return "single";
		case AssignmentRule::Group:
			return "group";
		case AssignmentRule::Return:
			return "return";
		case AssignmentRule::Score:
			return "score";
		case AssignmentRule::NewShard:
			return "new shard";
		case AssignmentRule::Overflow:
			return "overflow";
		}
		return "unknown";
	}
}

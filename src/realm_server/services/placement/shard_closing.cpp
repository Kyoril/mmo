// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shard_closing.h"

#include <algorithm>

namespace mmo
{
	ClosingPlan PlanClosing(const ClosingInput& input, const std::vector<ClosingParty>& leaving)
	{
		std::vector<const ClosingParty*> parties;
		for (const ClosingParty& party : leaving)
		{
			parties.push_back(&party);
		}
		std::stable_sort(parties.begin(), parties.end(), [](const ClosingParty* a, const ClosingParty* b)
		{
			const bool prefersA = !a->preferred.is_nil();
			const bool prefersB = !b->preferred.is_nil();
			return prefersA != prefersB ? prefersA : a->members.size() > b->members.size();
		});

		std::vector<ClosingTarget> targets = input.targets;
		std::map<NodeId, uint32> nodeRoom = input.nodeRoom;
		ClosingPlan plan;

		for (const ClosingParty* party : parties)
		{
			const auto size = static_cast<uint32>(party->members.size());
			const auto hasRoom = [&](const ClosingTarget& target)
			{
				const auto node = nodeRoom.find(target.node);
				return target.players + size <= input.limit && (node == nodeRoom.end() || node->second >= size);
			};

			ClosingTarget* selected = nullptr;
			ShardView selectedView;
			for (ClosingTarget& target : targets)
			{
				if (!hasRoom(target))
				{
					continue;
				}

				ShardView view;
				if (const auto it = std::find_if(party->views.begin(), party->views.end(), [&target](const ShardView& v) { return v.id == target.id; });
					it != party->views.end())
				{
					view = *it;
				}
				view.id = target.id;
				view.players = target.players;

				const bool isPreferred = target.id == party->preferred;
				if (isPreferred || !selected || IsBetterShard(view, selectedView))
				{
					selected = &target;
					selectedView = view;
				}
				if (isPreferred)
				{
					break;
				}
			}

			if (!selected)
			{
				plan.missingPlaces += size;
				continue;
			}

			selected->players += size;
			if (const auto node = nodeRoom.find(selected->node); node != nodeRoom.end())
			{
				node->second -= size;
			}
			for (const uint64 member : party->members)
			{
				plan.targets.emplace(member, selected->id);
			}
		}

		return plan;
	}
}

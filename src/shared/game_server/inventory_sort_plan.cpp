// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "inventory_sort_plan.h"

#include "game_server/objects/game_item_s.h"
#include "shared/proto_data/items.pb.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

namespace mmo
{
	namespace
	{
		constexpr uint32 spellChargeCount = 5;

		/// Orders items that may be stacked together next to each other, fullest stack first.
		bool sortsBefore(const std::shared_ptr<GameItemS>& a, const std::shared_ptr<GameItemS>& b)
		{
			const auto& entryA = a->GetEntry();
			const auto& entryB = b->GetEntry();

			// Swapped sides sort descending.
			const auto keyA = std::make_tuple(entryA.itemclass(), entryA.subclass(), entryB.quality(), entryB.itemlevel(), entryA.id(),
				a->Get<uint32>(object_fields::ItemFlags), a->Get<uint64>(object_fields::Creator), b->GetStackCount(), a->GetGuid());
			const auto keyB = std::make_tuple(entryB.itemclass(), entryB.subclass(), entryA.quality(), entryA.itemlevel(), entryB.id(),
				b->Get<uint32>(object_fields::ItemFlags), b->Get<uint64>(object_fields::Creator), a->GetStackCount(), b->GetGuid());
			return keyA < keyB;
		}
	}

	bool CanStackTogether(const GameItemS& a, const GameItemS& b)
	{
		if (a.GetEntry().id() != b.GetEntry().id() ||
			a.GetEntry().maxstack() <= 1 ||
			a.Get<uint32>(object_fields::ItemFlags) != b.Get<uint32>(object_fields::ItemFlags) ||
			a.Get<uint64>(object_fields::Creator) != b.Get<uint64>(object_fields::Creator) ||
			a.Get<uint32>(object_fields::Durability) != b.Get<uint32>(object_fields::Durability))
		{
			return false;
		}

		for (uint32 i = 0; i < spellChargeCount; ++i)
		{
			if (a.Get<uint32>(object_fields::SpellCharges + i) != b.Get<uint32>(object_fields::SpellCharges + i))
			{
				return false;
			}
		}

		return true;
	}

	InventorySortPlan PlanInventorySort(std::vector<std::shared_ptr<GameItemS>> items)
	{
		std::sort(items.begin(), items.end(), sortsBefore);

		InventorySortPlan plan;
		for (const auto& item : items)
		{
			uint32 remaining = item->GetStackCount();

			if (!plan.items.empty() && CanStackTogether(*plan.items.back().item, *item))
			{
				SortedItem& target = plan.items.back();
				const uint32 maxStack = item->GetEntry().maxstack();
				const uint32 space = maxStack > target.stackCount ? maxStack - target.stackCount : 0;
				const uint32 moved = std::min(space, remaining);
				target.stackCount += moved;
				remaining -= moved;

				if (remaining == 0)
				{
					plan.merged.push_back(item);
					continue;
				}
			}

			plan.items.push_back({ item, remaining });
		}

		return plan;
	}

	bool IsSortPlanLossless(const std::vector<std::shared_ptr<GameItemS>>& items, const InventorySortPlan& plan)
	{
		std::map<uint32, uint64> before;
		std::map<uint32, uint64> after;
		std::set<const GameItemS*> remaining;

		for (const auto& item : items)
		{
			before[item->GetEntry().id()] += item->GetStackCount();
			remaining.insert(item.get());
		}

		for (const auto& sorted : plan.items)
		{
			after[sorted.item->GetEntry().id()] += sorted.stackCount;
			if (sorted.stackCount == 0 || remaining.erase(sorted.item.get()) != 1)
			{
				return false;
			}
		}

		for (const auto& item : plan.merged)
		{
			if (remaining.erase(item.get()) != 1)
			{
				return false;
			}
		}

		return remaining.empty() && before == after;
	}
}

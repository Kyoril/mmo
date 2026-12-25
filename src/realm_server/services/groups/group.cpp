// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "group.h"

#include "base/macros.h"
#include "game/item.h"

#include <algorithm>

namespace mmo
{
	Group::Group(const uint64 id, const uint64 leader, String leaderName)
		: m_id(id)
		, m_leader(leader)
	{
		m_members.emplace(leader, std::move(leaderName));
	}

	uint64 Group::FindMember(const String& name) const
	{
		const auto it = std::find_if(m_members.begin(), m_members.end(), [&name](const auto& member) { return member.second == name; });
		return it != m_members.end() ? it->first : 0;
	}

	bool Group::Add(const uint64 character, String name)
	{
		return !IsFull() && m_members.emplace(character, std::move(name)).second;
	}

	bool Group::Remove(const uint64 character)
	{
		if (m_members.erase(character) == 0)
		{
			return false;
		}
		ASSERT(!m_members.empty());

		if (m_leader == character)
		{
			m_leader = m_members.begin()->first;
		}
		if (m_loot.master == character)
		{
			m_loot.master = m_leader;
		}
		return true;
	}

	bool Group::SetName(const uint64 character, String name)
	{
		const auto it = m_members.find(character);
		if (it == m_members.end())
		{
			return false;
		}

		it->second = std::move(name);
		return true;
	}

	bool Group::SetLeader(const uint64 character)
	{
		if (!IsMember(character))
		{
			return false;
		}

		m_leader = character;
		return true;
	}

	bool Group::SetLoot(GroupLoot loot)
	{
		if (loot.method > loot_method::GroupLoot || loot.threshold > item_quality::Legendary)
		{
			return false;
		}

		if (loot.method != loot_method::MasterLoot)
		{
			loot.master = 0;
		}
		else if (!IsMember(loot.master))
		{
			loot.master = m_leader;
		}
		m_loot = loot;
		return true;
	}
}

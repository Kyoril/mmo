// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "group_sessions.h"

#include <algorithm>

namespace mmo
{
	void GroupSessions::Begin(const uint64 session, const uint64 character)
	{
		Remove(session);
		m_sessions[session] = character;
		++m_played[character];
	}

	void GroupSessions::Remove(const uint64 session)
	{
		const auto it = m_sessions.find(session);
		if (it == m_sessions.end())
		{
			return;
		}

		const uint64 character = it->second;
		m_sessions.erase(it);
		if (--m_played[character] > 0)
		{
			return;
		}
		m_played.erase(character);

		const auto group = m_groupOf.find(character);
		if (group == m_groupOf.end())
		{
			return;
		}

		const std::vector<GroupMember>& members = m_rosters.at(group->second).members;
		if (std::ranges::none_of(members, [this](const GroupMember& member) { return IsPlayed(member.character); }))
		{
			Forget(group->second);
		}
	}

	RosterChange GroupSessions::SetRoster(const GroupRoster& roster)
	{
		RosterChange change;
		const auto isMember = [&roster](const uint64 character)
		{
			return std::ranges::any_of(roster.members, [character](const GroupMember& member) { return member.character == character; });
		};

		if (const auto known = m_rosters.find(roster.group); known != m_rosters.end())
		{
			const GroupRoster& before = known->second;
			change.isNewLeader = before.leader != roster.leader;
			change.isNewLoot = before.lootMethod != roster.lootMethod || before.lootMaster != roster.lootMaster || before.lootThreshold != roster.lootThreshold;
			for (const GroupMember& member : before.members)
			{
				if (IsPlayed(member.character) && !isMember(member.character))
				{
					change.removed.push_back(member.character);
				}
			}
		}

		for (const GroupMember& member : roster.members)
		{
			if (!IsPlayed(member.character))
			{
				continue;
			}

			change.members.push_back(member.character);
			const auto before = m_groupOf.find(member.character);
			if (before == m_groupOf.end() || before->second != roster.group)
			{
				change.joined.push_back(member.character);
			}
		}

		Forget(roster.group);
		if (!change.members.empty())
		{
			m_rosters[roster.group] = roster;
			for (const GroupMember& member : roster.members)
			{
				m_groupOf[member.character] = roster.group;
			}
		}
		return change;
	}

	std::vector<uint64> GroupSessions::Disband(const uint64 group)
	{
		std::vector<uint64> members;
		if (const auto it = m_rosters.find(group); it != m_rosters.end())
		{
			for (const GroupMember& member : it->second.members)
			{
				if (IsPlayed(member.character))
				{
					members.push_back(member.character);
				}
			}
			Forget(group);
		}
		return members;
	}

	const GroupRoster* GroupSessions::GetRoster(const uint64 character) const
	{
		const auto it = m_groupOf.find(character);
		return it != m_groupOf.end() ? &m_rosters.at(it->second) : nullptr;
	}

	bool GroupSessions::IsOnline(const uint64 viewer, const uint64 member, const WorkerId worker) const
	{
		const GroupRoster* const roster = GetRoster(viewer);
		return roster && std::ranges::any_of(roster->members, [member, worker](const GroupMember& entry)
		{
			return entry.character == member && entry.isOnline && entry.worker == worker;
		});
	}

	std::map<WorkerId, std::vector<uint64>> GroupSessions::GetOnline(const uint64 character, const std::vector<uint64>& except) const
	{
		std::map<WorkerId, std::vector<uint64>> online;
		if (const GroupRoster* const roster = GetRoster(character))
		{
			for (const GroupMember& member : roster->members)
			{
				if (member.isOnline && std::ranges::find(except, member.character) == except.end())
				{
					online[member.worker].push_back(member.character);
				}
			}
		}
		return online;
	}

	void GroupSessions::Forget(const uint64 group)
	{
		const auto it = m_rosters.find(group);
		if (it == m_rosters.end())
		{
			return;
		}

		for (const GroupMember& member : it->second.members)
		{
			if (const auto known = m_groupOf.find(member.character); known != m_groupOf.end() && known->second == group)
			{
				m_groupOf.erase(known);
			}
		}
		m_rosters.erase(it);
	}
}

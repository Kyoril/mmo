// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "group_placement.h"

namespace mmo
{
	GroupPlacement::GroupPlacement(MessageBus& bus, ShardService& shards)
		: m_shards(shards)
	{
		bus.Subscribe<GroupChanged>(Endpoint::Service(ServiceId::Placement), [this](const GroupChanged& event) { OnGroupChanged(event); });
	}

	void GroupPlacement::OnArrived(const uint64 character)
	{
		if (const KnownGroup* const group = FindGroupOf(character))
		{
			m_shards.ReconcileGroup(m_groupOf.at(character), group->leader, group->members);
		}
	}

	uint64 GroupPlacement::GetGroup(const uint64 character) const
	{
		const auto it = m_groupOf.find(character);
		return it != m_groupOf.end() ? it->second : 0;
	}

	InstanceId GroupPlacement::FindBinding(const uint64 character, const MapId map) const
	{
		const KnownGroup* const group = FindGroupOf(character);
		if (!group)
		{
			return {};
		}

		const auto it = group->bindings.find(map);
		return it != group->bindings.end() ? it->second : InstanceId();
	}

	bool GroupPlacement::Bind(const uint64 character, const MapId map, const InstanceId& instance)
	{
		const uint64 group = GetGroup(character);
		if (group == 0)
		{
			return false;
		}

		m_groups.at(group).bindings[map] = instance;
		return true;
	}

	std::map<MapId, InstanceId> GroupPlacement::GetBindings(const uint64 character) const
	{
		const KnownGroup* const group = FindGroupOf(character);
		return group ? group->bindings : std::map<MapId, InstanceId>();
	}

	void GroupPlacement::RemoveInstance(const InstanceId& instance)
	{
		for (auto& [id, group] : m_groups)
		{
			std::erase_if(group.bindings, [&instance](const auto& binding) { return binding.second == instance; });
		}
	}

	void GroupPlacement::OnGroupChanged(const GroupChanged& event)
	{
		KnownGroup& group = m_groups[event.group];
		for (const uint64 member : group.members)
		{
			m_groupOf.erase(member);
		}

		if (event.members.empty())
		{
			m_groups.erase(event.group);
			m_shards.ForgetGroup(event.group);
			return;
		}

		group.leader = event.leader;
		group.members = event.members;
		for (const uint64 member : group.members)
		{
			m_groupOf[member] = event.group;
		}
		m_shards.ReconcileGroup(event.group, group.leader, group.members);
	}

	const GroupPlacement::KnownGroup* GroupPlacement::FindGroupOf(const uint64 character) const
	{
		const auto it = m_groupOf.find(character);
		return it != m_groupOf.end() ? &m_groups.at(it->second) : nullptr;
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "dungeon_places.h"

#include <algorithm>

namespace mmo
{
	DungeonPlaces::DungeonPlaces(const ShardDirectory& directory, GroupPlacement& groups)
		: m_directory(directory)
		, m_groups(groups)
	{
	}

	DungeonPlaces::Choice DungeonPlaces::Choose(const PlaceCharacter& request) const
	{
		if (!request.wanted.is_nil())
		{
			return { request.wanted, true };
		}

		InstanceId instance = FindInstance(request.character, request.map);
		if (request.isLogin != 0)
		{
			const std::optional<DungeonEntrance> entrance = m_entrances.Find(request.character);
			if (instance.is_nil() && entrance && Exists(entrance->instance))
			{
				instance = entrance->instance;
			}

			// It would stand somewhere in the middle of a new instance, which its group may have opened already.
			if (const auto outside = m_entrances.FindIfInstanceIsGone(request.character, instance, !instance.is_nil()))
			{
				return { InstanceId(), false, outside };
			}
		}

		return { instance.is_nil() ? GenerateInstanceId() : instance };
	}

	InstanceId DungeonPlaces::FindInstance(const uint64 character, const MapId map) const
	{
		if (const GroupPlacement::KnownGroup* const group = m_groups.FindGroupOf(character))
		{
			const InstanceId shared = m_groups.FindBinding(character, map);
			if (Exists(shared))
			{
				return shared;
			}

			// The leader may have been in there before the group was founded.
			if (!m_visitors.contains(group->leader))
			{
				const InstanceId ofLeader = m_directory.GetDungeonOf(group->leader);
				if (const auto location = m_directory.LocateDungeon(ofLeader); location && location->mapId == map)
				{
					return ofLeader;
				}
			}
		}

		if (const auto own = m_own.find(character); own != m_own.end())
		{
			if (const auto binding = own->second.find(map); binding != own->second.end() && Exists(binding->second))
			{
				return binding->second;
			}
		}
		return {};
	}

	void DungeonPlaces::SetEntrance(const uint64 character, const DungeonEntrance& entrance)
	{
		m_entrances.Set(character, entrance);
	}

	void DungeonPlaces::OnPlaced(const uint64 character, const MapId map, const InstanceId& instance, const bool isVisitor)
	{
		if (isVisitor)
		{
			m_visitors.insert(character);
			return;
		}

		m_visitors.erase(character);
		if (!m_groups.Bind(character, map, instance))
		{
			m_own[character][map] = instance;
		}
	}

	void DungeonPlaces::OnArrived(const uint64 character)
	{
		const InstanceId dungeon = m_directory.GetDungeonOf(character);
		if (dungeon.is_nil())
		{
			m_entrances.Remove(character);
			m_visitors.erase(character);
			return;
		}

		// A visitor does not come back into this instance.
		const bool isVisitor = m_visitors.contains(character);
		m_entrances.SetInstance(character, isVisitor ? InstanceId() : dungeon);

		// Who became a member on the way got its place alone. The group would open a second instance.
		const auto location = m_directory.LocateDungeon(dungeon);
		if (!isVisitor && location && FindInstance(character, location->mapId) == dungeon)
		{
			m_groups.Bind(character, location->mapId, dungeon);
		}
	}

	void DungeonPlaces::RemoveClosed()
	{
		const auto isClosed = [this](const InstanceId& instance) { return !Exists(instance); };
		m_groups.RemoveBindings(isClosed);
		for (auto own = m_own.begin(); own != m_own.end();)
		{
			std::erase_if(own->second, [&isClosed](const auto& binding) { return isClosed(binding.second); });
			own = own->second.empty() ? m_own.erase(own) : std::next(own);
		}
	}

	std::map<MapId, InstanceId> DungeonPlaces::GetBindings(const uint64 character) const
	{
		std::map<MapId, InstanceId> bindings;
		if (m_groups.FindGroupOf(character))
		{
			bindings = m_groups.GetBindings(character);
		}
		else if (const auto own = m_own.find(character); own != m_own.end())
		{
			bindings = own->second;
		}

		std::erase_if(bindings, [this](const auto& binding) { return !Exists(binding.second); });
		return bindings;
	}

	std::vector<uint64> DungeonPlaces::GetBound(const InstanceId& instance) const
	{
		std::vector<uint64> bound = m_groups.GetBound(instance);
		for (const auto& [character, bindings] : m_own)
		{
			const bool isBound = std::any_of(bindings.begin(), bindings.end(), [&instance](const auto& binding) { return binding.second == instance; });
			if (isBound && std::find(bound.begin(), bound.end(), character) == bound.end())
			{
				bound.push_back(character);
			}
		}
		return bound;
	}
}

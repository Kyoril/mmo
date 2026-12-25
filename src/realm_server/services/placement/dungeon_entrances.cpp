// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "dungeon_entrances.h"

namespace mmo
{
	void DungeonEntrances::Set(const uint64 characterGuid, const DungeonEntrance& entrance)
	{
		m_entrances[characterGuid] = entrance;
	}

	void DungeonEntrances::SetInstance(const uint64 characterGuid, const InstanceId& instance)
	{
		if (const auto it = m_entrances.find(characterGuid); it != m_entrances.end())
		{
			it->second.instance = instance;
		}
	}

	std::optional<DungeonEntrance> DungeonEntrances::FindIfInstanceIsGone(const uint64 characterGuid, const InstanceId& instance, const bool isRunning) const
	{
		const std::optional<DungeonEntrance> entrance = Find(characterGuid);
		if (!entrance || (isRunning && (entrance->instance.is_nil() || entrance->instance == instance)))
		{
			return std::nullopt;
		}
		return entrance;
	}

	void DungeonEntrances::Remove(const uint64 characterGuid)
	{
		m_entrances.erase(characterGuid);
	}

	std::optional<DungeonEntrance> DungeonEntrances::Find(const uint64 characterGuid) const
	{
		const auto it = m_entrances.find(characterGuid);
		return it != m_entrances.end() ? std::optional(it->second) : std::nullopt;
	}
}

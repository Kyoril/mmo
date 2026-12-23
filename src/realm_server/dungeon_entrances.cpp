// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "dungeon_entrances.h"

#include "game/traversal.h"
#include "game_server/world/trigger_volume.h"
#include "math/math_utils.h"

namespace mmo
{
	namespace
	{
		constexpr float StepLength = 0.5f;
		constexpr float MaxDistance = 20.0f;

		/// Free space between the place and the trigger.
		constexpr float Margin = 1.0f;

		bool IsInEffectiveTrigger(const proto::AreaTriggerManager& triggers, const MapId mapId, const Vector3& position)
		{
			for (const proto::AreaTriggerEntry& trigger : triggers.getTemplates().entry())
			{
				if (trigger.map() != mapId || trigger.on_enter_trigger() == 0)
				{
					continue;
				}

				const std::optional<UpdraftVolume> volume = ReadTriggerVolume(trigger);
				if (volume && IsInsideVolume(*volume, position))
				{
					return true;
				}
			}
			return false;
		}
	}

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

	DungeonEntrance StepOutOfTriggers(const proto::AreaTriggerManager& triggers, const DungeonEntrance& entrance)
	{
		if (!IsInEffectiveTrigger(triggers, entrance.mapId, entrance.position))
		{
			return entrance;
		}

		const Vector3 back = FacingToDirection(Radian(entrance.facing)) * -1.0f;
		for (float distance = StepLength; distance <= MaxDistance; distance += StepLength)
		{
			if (IsInEffectiveTrigger(triggers, entrance.mapId, entrance.position + back * distance))
			{
				continue;
			}

			const Vector3 position = entrance.position + back * (distance + Margin);
			return { entrance.mapId, position, entrance.facing };
		}
		return entrance;
	}
}

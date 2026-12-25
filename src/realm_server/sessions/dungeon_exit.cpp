// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "dungeon_exit.h"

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

	DungeonExit StepOutOfTriggers(const proto::AreaTriggerManager& triggers, const DungeonExit& exit)
	{
		if (!IsInEffectiveTrigger(triggers, exit.mapId, exit.position))
		{
			return exit;
		}

		const Vector3 back = FacingToDirection(Radian(exit.facing)) * -1.0f;
		for (float distance = StepLength; distance <= MaxDistance; distance += StepLength)
		{
			if (IsInEffectiveTrigger(triggers, exit.mapId, exit.position + back * distance))
			{
				continue;
			}

			const Vector3 position = exit.position + back * (distance + Margin);
			return { exit.mapId, position, exit.facing };
		}
		return exit;
	}
}

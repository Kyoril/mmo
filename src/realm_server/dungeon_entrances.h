// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/game.h"
#include "math/vector3.h"
#include "shared/proto_data/project.h"

#include <map>
#include <optional>

namespace mmo
{
	/// A place outside of a dungeon.
	struct DungeonEntrance
	{
		MapId mapId = 0;
		Vector3 position;

		/// In radians.
		float facing = 0.0f;

		/// The instance the character is in, nil until it has got there or if it only visits somebody.
		InstanceId instance;
	};

	/// Remembers where characters entered the dungeon they are in. Whoever logs in inside of a dungeon whose
	/// instance is gone is put there. Kept in memory only and across sessions.
	class DungeonEntrances final
	{
	public:
		void Set(uint64 characterGuid, const DungeonEntrance& entrance);

		/// Called when the character has arrived in an instance of a dungeon.
		void SetInstance(uint64 characterGuid, const InstanceId& instance);

		void Remove(uint64 characterGuid);

		[[nodiscard]] std::optional<DungeonEntrance> Find(uint64 characterGuid) const;

		/// The place for a character that logs in inside of a dungeon but cannot get back to its instance.
		/// @param instance The instance the character would get into.
		/// @param isRunning Whether a world node runs that instance.
		[[nodiscard]] std::optional<DungeonEntrance> FindIfInstanceIsGone(uint64 characterGuid, const InstanceId& instance, bool isRunning) const;

	private:
		std::map<uint64, DungeonEntrance> m_entrances;
	};

	/// Characters enter a dungeon by walking into an area trigger. Put back to the place where that happened,
	/// they would be in there again at once. This moves the place back against the walking direction until it
	/// is outside of every trigger that does something. A place deep inside a big trigger is left alone.
	[[nodiscard]] DungeonEntrance StepOutOfTriggers(const proto::AreaTriggerManager& triggers, const DungeonEntrance& entrance);
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/game.h"
#include "math/vector3.h"
#include "shared/proto_data/project.h"

namespace mmo
{
	/// The place in front of a dungeon where a character is put if it cannot get back inside.
	struct DungeonExit
	{
		MapId mapId = 0;
		Vector3 position;

		/// In radians.
		float facing = 0.0f;
	};

	/// Characters enter a dungeon by walking into an area trigger. Put back to the place where that happened,
	/// they would be in there again at once. This moves the place back against the walking direction until it
	/// is outside of every trigger that does something. A place deep inside a big trigger is left alone.
	[[nodiscard]] DungeonExit StepOutOfTriggers(const proto::AreaTriggerManager& triggers, const DungeonExit& exit);
}

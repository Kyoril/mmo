// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/traversal.h"

#include <optional>

namespace mmo
{
	namespace proto
	{
		class AreaTriggerEntry;
	}

	/// Reads the shape of an area trigger, with the same rules as the area-trigger containment test
	/// (Player::IsPointInTrigger): a radius wins, box_x/y/z are the full size of the box.
	/// @param trigger The area trigger.
	/// @return The volume with strength 0, or nullopt when the trigger has no usable shape.
	[[nodiscard]] std::optional<UpdraftVolume> ReadTriggerVolume(const proto::AreaTriggerEntry& trigger);
}

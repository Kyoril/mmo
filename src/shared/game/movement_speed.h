// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "movement_type.h"

namespace mmo
{
	/// @brief Movement speed of a unit without any effects and without a speed of its own, as every
	///	player character has it. The movement clips of the character rigs are authored for these speeds.
	/// @param type The kind of movement.
	/// @return Speed in world units per second (radians per second for Turn).
	[[nodiscard]] constexpr float GetDefaultMovementSpeed(const MovementType type)
	{
		switch (type)
		{
		case movement_type::Walk:
			return 2.5f;
		case movement_type::Run:
			return 7.0f;
		case movement_type::Backwards:
			return 4.5f;
		case movement_type::Swim:
			return 4.75f;
		case movement_type::SwimBackwards:
			return 2.5f;
		case movement_type::Turn:
			return 3.1415927f;
		case movement_type::Flight:
			return 7.0f;
		case movement_type::FlightBackwards:
			return 4.5f;
		default:
			return 0.0f;
		}
	}
}

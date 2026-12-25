// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>

#include "game/movement_info.h"
#include "game/movement_speed.h"

namespace mmo
{
	/// @brief Slowest rate a movement clip is played at. Below it a heavily slowed unit would look
	///	frozen, so its feet slide a little instead.
	constexpr float MinMovementAnimationRate = 0.4f;

	/// @brief Fastest rate a movement clip is played at, so a charge does not turn into a blur.
	constexpr float MaxMovementAnimationRate = 2.0f;

	/// @brief Picks the speed that applies to a moving unit, matching what the movement code uses.
	/// @param movementFlags The unit's movement flags (movement_flags::*).
	/// @param swimming Whether the unit swims.
	/// @param pathMoving Whether the unit follows a server path, which always leads forward.
	/// @return The movement type whose speed the unit moves at.
	[[nodiscard]] inline MovementType GetAnimatedMovementType(const uint32 movementFlags, const bool swimming, const bool pathMoving)
	{
		const bool backward = !pathMoving &&
			(movementFlags & movement_flags::Backward) != 0 &&
			(movementFlags & movement_flags::Forward) == 0;

		if (swimming)
		{
			return backward ? movement_type::SwimBackwards : movement_type::Swim;
		}

		if (backward)
		{
			return movement_type::Backwards;
		}

		return (movementFlags & movement_flags::WalkMode) != 0 ? movement_type::Walk : movement_type::Run;
	}

	/// @brief Converts a unit's movement speed into the rate its movement clips are played at, so the
	///	feet keep pace with the ground under speed effects.
	/// @param speed The unit's current speed in world units per second.
	/// @param type The kind of movement, which decides the speed the clips are authored for.
	/// @return Factor on top of the clip's own play rate. 1 for an unset or invalid speed.
	[[nodiscard]] inline float GetMovementAnimationRate(const float speed, const MovementType type)
	{
		const float authoredSpeed = GetDefaultMovementSpeed(type);

		// Written so that NaN fails the check as well.
		if (!(speed > 0.0f) || !(authoredSpeed > 0.0f))
		{
			return 1.0f;
		}

		return std::clamp(speed / authoredSpeed, MinMovementAnimationRate, MaxMovementAnimationRate);
	}
}

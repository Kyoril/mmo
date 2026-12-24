// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/math_utils.h"
#include "math/radian.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	/// How fast a creature turns on the spot, in radians per second: half a turn takes 0.6 seconds.
	constexpr float TurnInPlaceSpeed = 5.2f;

	/// Advances a turn on the spot by one frame, along the shorter way round.
	/// @param current The current facing.
	/// @param target The facing to end at.
	/// @param deltaTime Frame time in seconds.
	/// @param outFinished Set to true if the target facing was reached.
	/// @returns The new facing.
	inline Radian AdvanceTurnInPlace(const Radian& current, const Radian& target, const float deltaTime, bool& outFinished)
	{
		const float remaining = NormalizeFacingSigned(target - current).GetValueRadians();
		const float step = TurnInPlaceSpeed * std::max(deltaTime, 0.0f);
		if (std::fabs(remaining) <= step)
		{
			outFinished = true;
			return target;
		}

		outFinished = false;
		return NormalizeFacingPositive(current + Radian(std::copysign(step, remaining)));
	}
}

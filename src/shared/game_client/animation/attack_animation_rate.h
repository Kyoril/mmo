// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>

namespace mmo
{
	/// @brief Slowest rate an attack swing is played at, so a heavily slowed unit still visibly swings
	///	and its hit (sound, damage feedback) does not trail the resolved swing too far.
	constexpr float MinAttackAnimationRate = 0.5f;

	/// @brief Fastest rate an attack swing is played at, so an extreme haste stack still shows a swing.
	constexpr float MaxAttackAnimationRate = 4.0f;

	/// @brief Converts a unit's replicated attack speed multiplier into the rate its attack swing
	///	animations are played at.
	/// @param attackSpeedMultiplier The object_fields::AttackSpeedMultiplier value (1.3 = 30% faster).
	/// @return Factor on top of the clip's own play rate. 1 for an unset or invalid multiplier.
	[[nodiscard]] inline float GetAttackAnimationRate(const float attackSpeedMultiplier)
	{
		// Written so that NaN fails the check as well.
		if (!(attackSpeedMultiplier > 0.0f))
		{
			return 1.0f;
		}

		return std::clamp(attackSpeedMultiplier, MinAttackAnimationRate, MaxAttackAnimationRate);
	}
}

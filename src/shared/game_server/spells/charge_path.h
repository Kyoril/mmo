// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <vector>

namespace mmo
{
	class GameUnitS;

	/// @brief How much longer than the spell range the path of a charge may be.
	constexpr float MaxChargePathRangeFactor = 1.5f;

	/// @brief Gets the point a charging unit runs to: in front of the target, within melee reach.
	/// @param executer The unit that charges.
	/// @param target The unit that is charged at.
	/// @return The charge destination.
	Vector3 GetChargeDestination(const GameUnitS& executer, const GameUnitS& target);

	/// @brief Gets the length of a path.
	/// @param start Where the moving unit stands.
	/// @param path The path points. May or may not repeat the start position.
	/// @return The distance covered when following the path from the start position.
	float GetPathLength(const Vector3& start, const std::vector<Vector3>& path);

	/// @brief Checks whether a path is short enough for a charge.
	/// @param start Where the charging unit stands.
	/// @param path The path points.
	/// @param range The spell range. A range of 0 or less means unlimited.
	/// @return False if the path exceeds the range by more than MaxChargePathRangeFactor allows.
	bool IsChargePathInRange(const Vector3& start, const std::vector<Vector3>& path, float range);

	/// @brief Checks whether a unit can charge at a target without a long detour. The path has to
	///	lead into melee reach of the target and must not be much longer than the spell range.
	/// @param executer The unit that charges.
	/// @param target The unit that is charged at.
	/// @param range The spell range. A range of 0 or less means unlimited.
	/// @return True if there is a usable path.
	bool HasChargePath(GameUnitS& executer, const GameUnitS& target, float range);
}

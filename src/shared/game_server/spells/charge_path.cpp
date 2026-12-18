// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "charge_path.h"

#include "game_server/ai/unreachable_target.h"
#include "game_server/objects/game_unit_s.h"
#include "game_server/world/world_instance.h"

namespace mmo
{
	Vector3 GetChargeDestination(const GameUnitS& executer, const GameUnitS& target)
	{
		const Radian orientation = target.GetAngle(executer);
		return target.GetMover().GetCurrentLocation().GetRelativePosition(orientation.GetValueRadians(), executer.GetMeleeReach() * 0.5f);
	}

	float GetPathLength(const Vector3& start, const std::vector<Vector3>& path)
	{
		float length = 0.0f;
		Vector3 previous = start;
		for (const Vector3& point : path)
		{
			length += (point - previous).GetLength();
			previous = point;
		}

		return length;
	}

	bool IsChargePathInRange(const Vector3& start, const std::vector<Vector3>& path, const float range)
	{
		return range <= 0.0f || GetPathLength(start, path) <= range * MaxChargePathRangeFactor;
	}

	bool HasChargePath(GameUnitS& executer, const GameUnitS& target, const float range)
	{
		WorldInstance* world = executer.GetWorldInstance();
		const MapData* map = world ? world->GetMapData() : nullptr;
		if (!map)
		{
			return false;
		}

		// The same query UnitMover::MoveTo makes once the charge starts.
		const Vector3 start = executer.GetMover().GetCurrentLocation();
		const Vector3 destination = GetChargeDestination(executer, target);

		std::vector<Vector3> path;
		if (!map->CalculatePath(start, destination, path, executer.GetMovementAbilities()) || path.empty())
		{
			return false;
		}

		// Paths may be partial: one that ends at the near side of an obstacle is short, but does not
		// lead to the target.
		const float reach = executer.GetMeleeReach() + target.GetMeleeReach();
		if (UnreachableTargetTracker::EndsShortOfVictim(path.back(), destination, 0.0f, target.GetMover().GetCurrentLocation(), reach))
		{
			return false;
		}

		return IsChargePathInRange(start, path, range);
	}
}

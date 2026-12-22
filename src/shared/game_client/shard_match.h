// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/object_type_id.h"
#include "math/vector3.h"

#include <optional>
#include <vector>

namespace mmo
{
	/// A unit or object of one of two shards, seen by the client that changes between them.
	struct ShardStandIn
	{
		uint32 entry { 0 };
		ObjectTypeId type { ObjectTypeId::Object };
		Vector3 position;
		bool isMoving { false };
	};

	/// Finds what stood in the old shard where something of the new one stands: the same thing, less than
	/// half a metre away, both standing still. Players have none, as they are never the same.
	/// @param object What the new shard shows.
	/// @param candidates What the old shard showed.
	/// @return Index of the nearest one.
	inline std::optional<size_t> FindStandIn(const ShardStandIn& object, const std::vector<ShardStandIn>& candidates)
	{
		constexpr float maxDistance = 0.5f;
		if (object.isMoving || object.type == ObjectTypeId::Player)
		{
			return std::nullopt;
		}

		std::optional<size_t> best;
		float bestDistance = maxDistance * maxDistance;
		for (size_t i = 0; i < candidates.size(); ++i)
		{
			const ShardStandIn& candidate = candidates[i];
			if (candidate.isMoving || candidate.entry != object.entry || candidate.type != object.type)
			{
				continue;
			}

			const float distance = (candidate.position - object.position).GetSquaredLength();
			if (distance < bestDistance)
			{
				best = i;
				bestDistance = distance;
			}
		}
		return best;
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/vector3.h"

#include <algorithm>

namespace mmo
{
	/// Decides whether a character can be where its client says after a change of the shard. It moved
	/// on while no world node was watching.
	/// @param handedOver Where the old node knew it last.
	/// @param reported Where its client says it is.
	/// @param speed Its speed in metres per second.
	/// @param elapsedMs How long this node has had the character. Only the first seconds count, or a
	///        client could get anywhere by reporting late.
	/// @param falling Whether the client says it is falling, so that any depth is possible.
	inline bool IsArrivalPlausible(const Vector3& handedOver, const Vector3& reported, const float speed, const GameTime elapsedMs, const bool falling)
	{
		// Same tolerance as the speed check of ordinary movement, and a second for the time before
		// this node had the character.
		constexpr float speedTolerance = 1.35f;
		constexpr float extraSeconds = 1.0f;
		constexpr float extraDistance = 0.5f;
		constexpr GameTime maxElapsedMs = 2000;

		const float limit = speed * speedTolerance * (static_cast<float>(std::min(elapsedMs, maxElapsedMs)) / 1000.0f + extraSeconds) + extraDistance;
		const float x = reported.x - handedOver.x;
		const float z = reported.z - handedOver.z;
		const float height = reported.y - handedOver.y;

		// Written so that a comparison with NaN fails.
		return x * x + z * z <= limit * limit && height <= limit && (falling ? height <= 0.0f || height <= limit : height >= -limit);
	}
}

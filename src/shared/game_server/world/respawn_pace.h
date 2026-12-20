// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/clock.h"
#include "base/typedefs.h"

#include <algorithm>

namespace mmo
{
	/// How fast a spawn point replaces its creatures, decided by the number of players around it.
	struct RespawnPace
	{
		/// True if the respawn delay counts from the death of a creature, false if it only starts once
		/// the corpse is gone.
		bool fromDeath;

		/// Share of the authored respawn delay to wait, in percent.
		uint32 delayPercent;
	};

	namespace respawn_pace
	{
		/// Horizontal distance around a spawn point in which players count.
		constexpr float PlayerRadius = 80.0f;

		/// Below this many players, spawn points respawn at their authored pace. A full party of five
		/// does not count as a crowd.
		constexpr uint32 MinCrowd = 6;

		/// From this many players on the pace does not change any more, so nobody has to count further.
		constexpr uint32 MaxCrowd = 20;

		/// Crowds never shorten a delay below this.
		constexpr GameTime MinDelay = 5 * constants::OneSecond;
	}

	/// Gets the pace for a number of players around a spawn point.
	constexpr RespawnPace GetRespawnPace(const uint32 playerCount)
	{
		if (playerCount >= respawn_pace::MaxCrowd)
		{
			return { true, 10 };
		}

		if (playerCount >= 10)
		{
			return { true, 25 };
		}

		if (playerCount >= respawn_pace::MinCrowd)
		{
			return { true, 50 };
		}

		return { false, 100 };
	}

	/// Gets the respawn delay at the given pace.
	/// @param baseDelay The authored delay in milliseconds.
	/// @param pace The pace to apply.
	/// @return The delay in milliseconds, never longer than baseDelay.
	constexpr GameTime GetRespawnDelay(const GameTime baseDelay, const RespawnPace& pace)
	{
		// Divide first: an absurdly long authored delay must not overflow
		const GameTime scaled = baseDelay / 100 * pace.delayPercent + baseDelay % 100 * pace.delayPercent / 100;
		return std::min(baseDelay, std::max(scaled, respawn_pace::MinDelay));
	}
}

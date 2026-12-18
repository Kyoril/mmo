// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "customizable_avatar_definition.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	/// The body height a player picks in character creation. It is stored as a scalar customization
	/// value under a reserved property group id, so no avatar definition (.char file) has to declare
	/// it, and it travels and persists with the rest of the customization.
	namespace character_height
	{
		/// Reserved property group id. Avatar definitions number their own groups upwards from 1.
		constexpr uint32 PropertyGroupId = 0x7F000001;

		/// The height of a character which did not choose one (1.0 = 100%).
		constexpr float DefaultScale = 1.0f;

		/// The lowest and highest height a race allows.
		struct Limits
		{
			float min = DefaultScale;
			float max = DefaultScale;
		};

		/// Reads the height limits of a race. Broken data (not finite, not positive or swapped
		/// limits) falls back to the default height only.
		/// @param race The race entry, either the server's or the client's message.
		template <class RaceEntry>
		[[nodiscard]] Limits GetLimits(const RaceEntry& race)
		{
			const Limits limits{ race.min_height_scale(), race.max_height_scale() };
			if (!std::isfinite(limits.min) || !std::isfinite(limits.max) || limits.min <= 0.0f || limits.min > limits.max)
			{
				return Limits{};
			}

			return limits;
		}

		/// Forces a height into the limits. A value which is not finite becomes the default height.
		[[nodiscard]] inline float ClampScale(const float scale, const Limits& limits)
		{
			return std::clamp(std::isfinite(scale) ? scale : DefaultScale, limits.min, limits.max);
		}

		/// Gets the height chosen in a configuration, forced into the limits.
		[[nodiscard]] inline float GetScale(const AvatarConfiguration& configuration, const Limits& limits)
		{
			const auto it = configuration.scalarValues.find(PropertyGroupId);
			return ClampScale(it != configuration.scalarValues.end() ? it->second : DefaultScale, limits);
		}

		/// Stores a height in a configuration, forced into the limits. The default height is not
		/// stored, as a character without a value has it anyway.
		inline void SetScale(AvatarConfiguration& configuration, const float scale, const Limits& limits)
		{
			const float clamped = ClampScale(scale, limits);
			if (clamped == DefaultScale)
			{
				configuration.scalarValues.erase(PropertyGroupId);
				return;
			}

			configuration.scalarValues[PropertyGroupId] = clamped;
		}
	}
}

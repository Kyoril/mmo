// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <functional>
#include <optional>
#include <string_view>

namespace mmo
{
	/// When a character that has just entered the node is saved for the first time. Later saves follow in
	/// steps of the interval. Characters who enter together get different times, always the same for a guid.
	/// @param interval Must not be 0.
	/// @returns A time after now, at most one interval later.
	[[nodiscard]] inline GameTime GetFirstSaveTime(const uint64 characterGuid, const GameTime now, const GameTime interval)
	{
		// Multiplying by 2^64 divided by the golden ratio spreads successive guids evenly.
		const uint64 spread = (characterGuid * 0x9E3779B97F4A7C15ull) >> 32;
		return now + 1 + spread % interval;
	}

	/// Tells whether a character has changed since its last regular save.
	class SaveFilter final
	{
	public:
		/// @param state The serialized character. Remembered as saved.
		[[nodiscard]] bool IsChanged(const std::string_view state)
		{
			const size_t hash = std::hash<std::string_view>{}(state);
			if (m_savedHash == hash)
			{
				return false;
			}

			m_savedHash = hash;
			return true;
		}

	private:
		std::optional<size_t> m_savedHash;
	};
}

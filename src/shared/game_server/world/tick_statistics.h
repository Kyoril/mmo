// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <chrono>
#include <optional>

namespace mmo
{
	/// @brief Collects how long the ticks of the world take and sums them up once a minute.
	class TickStatistics final
	{
	public:
		using Clock = std::chrono::steady_clock;

		/// A tick longer than this counts as slow. It is as long as the pause between two ticks.
		static constexpr Clock::duration SlowTick = std::chrono::milliseconds(30);

		/// @brief The figures of one period.
		struct Summary
		{
			uint32 ticks = 0;
			double averageMs = 0.0;
			double longestMs = 0.0;
			/// Number of ticks longer than SlowTick.
			uint32 slowTicks = 0;
		};

	public:
		/// @brief Counts one tick.
		/// @param begin When the tick began.
		/// @param end When the tick ended.
		/// @return The figures of the period, this tick included, once a minute has passed since its
		///         first tick began. The next tick then starts a new period.
		std::optional<Summary> Add(Clock::time_point begin, Clock::time_point end);

	private:
		Clock::time_point m_periodBegin;
		Clock::duration m_total{};
		Clock::duration m_longest{};
		uint32 m_ticks = 0;
		uint32 m_slowTicks = 0;
	};
}

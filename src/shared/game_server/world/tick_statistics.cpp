// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "tick_statistics.h"

#include <algorithm>

namespace mmo
{
	std::optional<TickStatistics::Summary> TickStatistics::Add(const Clock::time_point begin, const Clock::time_point end)
	{
		constexpr Clock::duration period = std::chrono::minutes(1);
		using Milliseconds = std::chrono::duration<double, std::milli>;

		if (m_ticks == 0)
		{
			m_periodBegin = begin;
		}

		const Clock::duration duration = end - begin;
		++m_ticks;
		m_total += duration;
		m_longest = std::max(m_longest, duration);
		if (duration > SlowTick)
		{
			++m_slowTicks;
		}

		if (begin - m_periodBegin < period)
		{
			return std::nullopt;
		}

		const Summary summary{ m_ticks, Milliseconds(m_total).count() / m_ticks, Milliseconds(m_longest).count(), m_slowTicks };
		*this = TickStatistics{};
		return summary;
	}
}

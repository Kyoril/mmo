// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "breath_tracker.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// Smallest share of the duration that is left of the maximum, whatever auras take away.
		constexpr float minMaxShare = 0.1f;

		GameTime toMilliseconds(const float seconds)
		{
			return static_cast<GameTime>(std::ceil(static_cast<double>(seconds) * 1000.0));
		}
	}

	bool IsUnderWater(const float depth, const bool wasUnderWater, const BreathSettings& settings)
	{
		return depth > (wasUnderWater ? std::min(settings.surfaceDepth, settings.submergeDepth) : settings.submergeDepth);
	}

	void BreathTracker::Configure(const GameTime now, const BreathSettings& settings)
	{
		m_settings = settings;
		m_settings.durationSeconds = std::max(m_settings.durationSeconds, 1.0f);
		m_settings.drownIntervalMs = std::max<GameTime>(m_settings.drownIntervalMs, 100);
		m_max = m_settings.durationSeconds * std::max(minMaxShare, 1.0f + m_percent / 100.0f);
		Reset(now);
	}

	void BreathTracker::Reset(const GameTime now)
	{
		m_lastSettle = now;
		m_current = m_max;
		m_nextHit = 0;
	}

	void BreathTracker::SetCurrent(const GameTime now, const float seconds)
	{
		Reset(now);
		if (m_disabled)
		{
			return;
		}

		m_current = std::clamp(seconds, 0.0f, m_max);
		if (m_submerged && m_current <= 0.0f)
		{
			m_nextHit = now + m_settings.drownIntervalMs;
		}
	}

	void BreathTracker::SetSubmerged(const GameTime now, const bool submerged)
	{
		if (m_submerged == submerged)
		{
			return;
		}

		Settle(now);
		m_submerged = submerged;
		m_nextHit = m_submerged && !m_disabled && m_current <= 0.0f ? now + m_settings.drownIntervalMs : 0;
	}

	void BreathTracker::SetMaxPercent(const GameTime now, const float percent)
	{
		Settle(now);

		const float share = m_current / m_max;
		m_percent = percent;
		m_max = m_settings.durationSeconds * std::max(minMaxShare, 1.0f + m_percent / 100.0f);
		m_current = m_max * share;
	}

	void BreathTracker::SetDisabled(const GameTime now, const bool disabled)
	{
		if (m_disabled == disabled)
		{
			return;
		}

		m_disabled = disabled;
		Reset(now);
	}

	uint32 BreathTracker::ConsumeDrowningHits(const GameTime now)
	{
		Settle(now);

		uint32 hits = 0;
		while (m_nextHit != 0 && now >= m_nextHit)
		{
			++hits;
			m_nextHit += m_settings.drownIntervalMs;
		}

		return hits;
	}

	float BreathTracker::GetCurrent(const GameTime now) const
	{
		if (m_disabled)
		{
			return m_max;
		}

		const float seconds = now > m_lastSettle ? static_cast<float>(now - m_lastSettle) / 1000.0f : 0.0f;
		return std::clamp(m_current + seconds * (m_submerged ? -1.0f : GetRefillRate()), 0.0f, m_max);
	}

	float BreathTracker::GetRate(const GameTime now) const
	{
		if (m_disabled)
		{
			return 0.0f;
		}

		const float current = GetCurrent(now);
		if (m_submerged)
		{
			return current > 0.0f ? -1.0f : 0.0f;
		}

		return current < m_max ? GetRefillRate() : 0.0f;
	}

	GameTime BreathTracker::GetNextEventTime(const GameTime now) const
	{
		if (m_nextHit != 0)
		{
			return m_nextHit;
		}

		const float rate = GetRate(now);
		if (rate < 0.0f)
		{
			return now + std::max<GameTime>(1, toMilliseconds(GetCurrent(now)));
		}

		if (rate > 0.0f)
		{
			return now + std::max<GameTime>(1, toMilliseconds((m_max - GetCurrent(now)) / rate));
		}

		return 0;
	}

	void BreathTracker::Settle(const GameTime now)
	{
		if (now <= m_lastSettle)
		{
			return;
		}

		if (!m_disabled && m_submerged && m_nextHit == 0)
		{
			const GameTime emptyTime = m_lastSettle + toMilliseconds(m_current);
			if (now >= emptyTime)
			{
				m_nextHit = emptyTime + m_settings.drownIntervalMs;
			}
		}

		m_current = m_nextHit != 0 ? 0.0f : GetCurrent(now);
		m_lastSettle = now;

		// Rounding can empty the breath a moment before the time calculated above
		if (!m_disabled && m_submerged && m_nextHit == 0 && m_current <= 0.0f)
		{
			m_nextHit = now + m_settings.drownIntervalMs;
		}
	}

	float BreathTracker::GetRefillRate() const
	{
		// Longer breath does not take longer to refill
		return m_max / std::max(m_settings.refillSeconds, 0.1f);
	}
}

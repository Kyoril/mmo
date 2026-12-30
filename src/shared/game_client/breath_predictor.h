// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <algorithm>

namespace mmo
{
	/// Shows the own character's breath between the server's writes. The server writes the breath together
	/// with its change per second whenever that rate changes, so the client only has to go on with it.
	class BreathPredictor final
	{
	public:
		/// How often (milliseconds) a changing breath is reported at most.
		static constexpr GameTime notifyIntervalMs = 100;

		/// Takes over what the server wrote.
		/// @param value Breath in seconds.
		/// @param maxValue Maximum breath in seconds, 0 if the character does not need to breathe.
		/// @param rate Change per second.
		void Anchor(const float value, const float maxValue, const float rate, const GameTime now)
		{
			m_value = value;
			m_max = maxValue;
			m_rate = rate;
			m_time = now;
			m_anchored = true;
		}

		/// @return Whether the server's values are known yet.
		[[nodiscard]] bool IsAnchored() const { return m_anchored; }

		/// @return The breath in seconds at the given time.
		[[nodiscard]] float GetCurrent(const GameTime now) const
		{
			const float seconds = now > m_time ? static_cast<float>(now - m_time) / 1000.0f : 0.0f;
			return std::clamp(m_value + m_rate * seconds, 0.0f, std::max(m_max, 0.0f));
		}

		/// @return The maximum in seconds, 0 if the character does not need to breathe.
		[[nodiscard]] float GetMax() const { return m_max; }

		/// @return True if the breath changed since the last time this returned true, at most once per interval.
		[[nodiscard]] bool ConsumeChange(const GameTime now)
		{
			const float current = GetCurrent(now);
			if (!m_anchored || (m_hasNotified && current == m_notifiedValue && m_max == m_notifiedMax) ||
				(m_hasNotified && now < m_notifyTime + notifyIntervalMs))
			{
				return false;
			}

			m_hasNotified = true;
			m_notifiedValue = current;
			m_notifiedMax = m_max;
			m_notifyTime = now;
			return true;
		}

	private:
		float m_value = 0.0f;
		float m_max = 0.0f;
		float m_rate = 0.0f;
		GameTime m_time = 0;
		bool m_anchored = false;
		bool m_hasNotified = false;
		float m_notifiedValue = 0.0f;
		float m_notifiedMax = 0.0f;
		GameTime m_notifyTime = 0;
	};
}

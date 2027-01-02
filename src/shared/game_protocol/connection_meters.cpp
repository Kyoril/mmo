// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "connection_meters.h"

#include <numeric>

namespace mmo
{
	namespace game
	{
		namespace
		{
			float ToMilliseconds(const std::chrono::steady_clock::duration duration)
			{
				return std::chrono::duration<float, std::milli>(duration).count();
			}
		}

		bool LatencyMeter::IsPingDue(const TimePoint now, const std::chrono::milliseconds interval) const
		{
			if (!m_lastPing)
			{
				return true;
			}
			return now - *m_lastPing >= (m_pendingSequence ? GiveUpTime : interval);
		}

		void LatencyMeter::OnPing(const uint32 sequence, const TimePoint now)
		{
			if (!m_pendingSequence)
			{
				m_waitingSince = now;
			}
			m_pendingSequence = sequence;
			m_isPendingValid = true;
			m_lastPing = now;
		}

		void LatencyMeter::OnPong(const uint32 sequence, const TimePoint now)
		{
			if (m_pendingSequence != sequence)
			{
				return;
			}

			m_pendingSequence.reset();
			if (!m_isPendingValid)
			{
				return;
			}

			m_samples.push_back(ToMilliseconds(now - *m_lastPing));
			if (m_samples.size() > SampleCount)
			{
				m_samples.pop_front();
			}
		}

		void LatencyMeter::OnStall(const TimePoint now)
		{
			m_isPendingValid = false;
			m_waitingSince = now;
		}

		void LatencyMeter::Reset()
		{
			*this = LatencyMeter();
		}

		std::optional<float> LatencyMeter::GetLatency(const TimePoint now) const
		{
			std::optional<float> latency;
			if (!m_samples.empty())
			{
				latency = std::accumulate(m_samples.begin(), m_samples.end(), 0.0f) / static_cast<float>(m_samples.size());
			}

			if (m_pendingSequence && now - m_waitingSince > HangTime)
			{
				const float waiting = ToMilliseconds(now - m_waitingSince);
				if (!latency || waiting > *latency)
				{
					latency = waiting;
				}
			}
			return latency;
		}

		void TrafficMeter::Update(const TrafficCounter& counter, const TimePoint now)
		{
			if (!m_samples.empty() && now - m_samples.back().time < SampleInterval)
			{
				return;
			}

			m_samples.push_back({ now, counter });

			// One sample at or before the beginning of the window stays, as the average needs its start.
			while (m_samples.size() > 2 && now - m_samples[1].time >= Window)
			{
				m_samples.pop_front();
			}
		}

		float TrafficMeter::GetSentPerSecond() const
		{
			return GetPerSecond(&TrafficCounter::sent);
		}

		float TrafficMeter::GetReceivedPerSecond() const
		{
			return GetPerSecond(&TrafficCounter::received);
		}

		float TrafficMeter::GetPerSecond(uint64 TrafficCounter::* const bytes) const
		{
			if (m_samples.size() < 2)
			{
				return 0.0f;
			}

			const Sample& first = m_samples.front();
			const Sample& last = m_samples.back();
			const float seconds = std::chrono::duration<float>(last.time - first.time).count();
			return static_cast<float>(last.counter.*bytes - first.counter.*bytes) / seconds;
		}
	}
}

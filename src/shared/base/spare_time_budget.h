// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <algorithm>

namespace mmo
{
	/// @brief Decides how long a frame may work on what can wait, like finishing streamed content.
	/// @remarks A fixed time per frame is free on a fast machine, but on a slow one it is just what the frame was short
	///          of: as long as a part of the world streams in, every frame comes too late. So the work only gets the time
	///          the rest of the frame leaves. It always gets a little, and the full time once it has waited for long.
	class SpareTimeBudget final
	{
	public:
		/// What a frame may take with the work, a bit less than a 60th of a second.
		static constexpr double FrameMilliseconds = 15.0;
		/// What the work gets in any case.
		static constexpr double MinMilliseconds = 1.5;
		/// How long there may be work left before it gets the full time.
		static constexpr double MaxWaitSeconds = 12.0;

	public:
		/// @brief Returns how many milliseconds the work gets in this frame.
		/// @param maxMilliseconds The full time.
		[[nodiscard]] double GetMilliseconds(const double maxMilliseconds) const
		{
			if (m_waitingSeconds >= MaxWaitSeconds)
			{
				return maxMilliseconds;
			}

			return std::clamp(FrameMilliseconds - m_otherMilliseconds, std::min(MinMilliseconds, maxMilliseconds), maxMilliseconds);
		}

		/// @brief Notes what came of a frame.
		/// @param frameSeconds Wall time of the frame.
		/// @param cpuMilliseconds How long the processor was busy with the whole frame.
		/// @param workMilliseconds How long the work took of that.
		/// @param isWorkLeft Whether the time was not enough for all of it.
		void EndFrame(const double frameSeconds, const double cpuMilliseconds, const double workMilliseconds, const bool isWorkLeft)
		{
			// Smoothed over some ten frames: a single slow one says nothing about the next
			m_otherMilliseconds += (std::max(0.0, cpuMilliseconds - workMilliseconds) - m_otherMilliseconds) * 0.1;
			m_waitingSeconds = isWorkLeft ? m_waitingSeconds + frameSeconds : 0.0;
		}

	private:
		double m_otherMilliseconds { 0.0 };
		double m_waitingSeconds { 0.0 };
	};
}

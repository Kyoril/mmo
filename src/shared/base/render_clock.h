// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <chrono>

namespace mmo
{
	/// @brief The time that moves what is only for the eye: water, wind, flickering lights, particles. It is the
	///        steady clock unless a tool that saves pictures sets it, so that the same shot gives the same picture.
	/// @remarks Set it from the main thread while no rendering or simulation work runs.
	class RenderClock final
	{
	public:
		using TimePoint = std::chrono::steady_clock::time_point;

		/// @brief The current time.
		[[nodiscard]] static TimePoint Now()
		{
			return s_fixed ? s_now : std::chrono::steady_clock::now();
		}

		/// @brief Whether the time only moves by Advance. Random numbers of effects repeat then as well.
		[[nodiscard]] static bool IsFixed()
		{
			return s_fixed;
		}

		/// @brief Seconds since the time was fixed; 0 if it is not.
		[[nodiscard]] static float GetFixedSeconds()
		{
			return s_fixed ? std::chrono::duration<float>(s_now.time_since_epoch()).count() : 0.0f;
		}

		/// @brief Stops the time at 0.
		static void Fix()
		{
			s_fixed = true;
			s_now = TimePoint{};
		}

		/// @brief Goes back to the steady clock.
		static void Release()
		{
			s_fixed = false;
		}

		/// @brief Moves a fixed time on; does nothing otherwise.
		static void Advance(const float seconds)
		{
			if (s_fixed)
			{
				s_now += std::chrono::duration_cast<TimePoint::duration>(std::chrono::duration<float>(seconds));
			}
		}

	private:
		static inline bool s_fixed = false;
		static inline TimePoint s_now{};
	};
}

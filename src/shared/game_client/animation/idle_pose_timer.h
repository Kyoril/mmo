// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo
{
	/// @brief Decides when a standing unit takes up its selected idle pose (/pose): shortly after it came
	///	to rest, or at once when the pose was selected just now or the unit has just appeared.
	class IdlePoseTimer final
	{
	public:
		/// @brief Seconds a unit stands still before it takes up its pose again.
		static constexpr float DelaySeconds = 3.0f;

		/// @brief Starts the wait again. Called while the unit does anything but stand still.
		void Restart()
		{
			m_seconds = 0.0f;
		}

		/// @brief Skips the wait, so the pose shows as soon as the unit stands still.
		void Skip()
		{
			m_seconds = DelaySeconds;
		}

		/// @brief Counts a frame in which the unit stood still.
		/// @param deltaTime Frame time in seconds.
		void Advance(const float deltaTime)
		{
			if (!IsReady())
			{
				m_seconds += deltaTime;
			}
		}

		/// @brief Returns true when the unit should show its pose.
		[[nodiscard]] bool IsReady() const
		{
			return m_seconds >= DelaySeconds;
		}

	private:
		float m_seconds{0.0f};
	};
}

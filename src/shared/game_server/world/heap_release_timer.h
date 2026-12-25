// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <optional>

namespace mmo
{
	/// @brief Decides when the memory of closed world instances is given back to the system.
	/// @details Giving it back costs the same for one instance as for ten, so it happens a while after
	/// the first one was closed and covers all that closed in the meantime. Instances that keep closing
	/// do not put it off any further.
	class HeapReleaseTimer final
	{
	public:
		/// How long after the first closed instance the memory is given back, in milliseconds.
		static constexpr GameTime Delay = 10000;

	public:
		/// @brief Notes that an instance was closed.
		/// @param now The current time in milliseconds.
		void OnMemoryFreed(const GameTime now)
		{
			if (!m_dueTime)
			{
				m_dueTime = now + Delay;
			}
		}

		/// @brief Whether the memory should be given back now.
		/// @param now The current time in milliseconds.
		/// @return True once per delay that has run out.
		[[nodiscard]] bool IsDue(const GameTime now)
		{
			if (!m_dueTime || now < *m_dueTime)
			{
				return false;
			}

			m_dueTime.reset();
			return true;
		}

	private:
		std::optional<GameTime> m_dueTime;
	};
}

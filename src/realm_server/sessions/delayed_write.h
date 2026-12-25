// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/clock.h"

#include <optional>
#include <utility>

namespace mmo
{
	/// Something that is changed often and written once for many changes, a while after the first one.
	class DelayedWrite
	{
	public:
		explicit DelayedWrite(const GameTime delay)
			: m_delay(delay)
		{
		}

	public:
		/// Has to be called after every change.
		void OnChange(const GameTime now)
		{
			if (!m_due)
			{
				m_due = now + m_delay;
			}
		}

		/// Whether it is time to write.
		[[nodiscard]] bool IsDue(const GameTime now) const { return m_due && now >= *m_due; }

		/// Whether there is something to write, due or not. Forgets it, as the caller writes it now.
		[[nodiscard]] bool Take() { return std::exchange(m_due, std::nullopt).has_value(); }

	private:
		GameTime m_delay;
		std::optional<GameTime> m_due;
	};
}

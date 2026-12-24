// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <algorithm>

namespace mmo
{
	/// Limits how many packets a client may send: a rate on average, with room for bursts.
	class PacketBudget final
	{
	public:
		explicit PacketBudget(const uint32 packetsPerSecond, const uint32 burst, const GameTime now)
			: m_packetsPerSecond(packetsPerSecond)
			, m_capacity(static_cast<uint64>(burst) * 1000)
			, m_available(m_capacity)
			, m_lastRefill(now)
		{
		}

		/// Counts one packet.
		/// @returns false if the client has sent too many.
		bool Spend(const GameTime now)
		{
			if (now > m_lastRefill)
			{
				// One packet costs 1000 units, and a millisecond brings in one unit per packet per second.
				// A long pause fills the budget anyway, so its length is capped to rule out an overflow.
				const uint64 elapsed = std::min<uint64>(now - m_lastRefill, 3600 * 1000);
				m_available = std::min(m_capacity, m_available + elapsed * m_packetsPerSecond);
				m_lastRefill = now;
			}

			if (m_available < 1000)
			{
				return false;
			}
			m_available -= 1000;
			return true;
		}

	private:
		uint64 m_packetsPerSecond;
		uint64 m_capacity;
		uint64 m_available;
		GameTime m_lastRefill;
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "services/operations/shutdown_manager.h"

#include "base/clock.h"
#include "base/macros.h"
#include "game/shutdown_countdown.h"

namespace mmo
{
	ShutdownManager::ShutdownManager(Clock clock, Scheduler scheduler)
		: m_clock(std::move(clock))
		, m_scheduler(std::move(scheduler))
	{
	}

	bool ShutdownManager::Schedule(const uint32 delaySeconds)
	{
		if (m_shuttingDown)
		{
			return false;
		}

		ASSERT(delaySeconds <= MaxShutdownDelaySeconds);

		++m_generation;
		m_pending = true;
		m_deadline = m_clock() + static_cast<GameTime>(delaySeconds) * constants::OneSecond;

		if (delaySeconds > 0)
		{
			announce(delaySeconds);
		}

		ArmNext(delaySeconds);
		return true;
	}

	bool ShutdownManager::Resume(const GameTime remaining)
	{
		if (m_shuttingDown)
		{
			return false;
		}

		++m_generation;
		m_pending = true;
		m_deadline = m_clock() + remaining;
		ArmNext(GetRemainingSeconds());
		return true;
	}

	bool ShutdownManager::Cancel()
	{
		if (m_shuttingDown || !m_pending)
		{
			return false;
		}

		++m_generation;
		m_pending = false;
		announce(ShutdownCountdownCancelled);
		return true;
	}

	uint32 ShutdownManager::GetRemainingSeconds() const
	{
		if (!m_pending)
		{
			return 0;
		}

		const GameTime now = m_clock();
		if (now >= m_deadline)
		{
			return 0;
		}

		return static_cast<uint32>((m_deadline - now + constants::OneSecond - 1) / constants::OneSecond);
	}

	void ShutdownManager::ArmNext(const uint32 remainingSeconds)
	{
		const uint32 mark = NextShutdownAnnouncement(remainingSeconds);
		const uint32 generation = m_generation;
		m_scheduler([this, generation, mark]() { OnTimer(generation, mark); },
			m_deadline - static_cast<GameTime>(mark) * constants::OneSecond);
	}

	void ShutdownManager::OnTimer(const uint32 generation, const uint32 mark)
	{
		if (generation != m_generation || !m_pending)
		{
			return;
		}

		if (mark == 0)
		{
			++m_generation;
			m_pending = false;
			m_shuttingDown = true;
			shutdownDue();
			return;
		}

		announce(mark);
		ArmNext(mark);
	}
}

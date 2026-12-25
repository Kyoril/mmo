// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/clock.h"
#include "base/non_copyable.h"
#include "base/timer_queue.h"

#include <functional>
#include <memory>

namespace mmo
{
	/// Does something again and again, until the timer queue is stopped or this object is gone.
	class RepeatingTimer final : public NonCopyable
	{
	public:
		/// @param interval From the end of one call to the next one. The first one comes after it.
		explicit RepeatingTimer(TimerQueue& timers, const GameTime interval, std::function<void()> work)
			: m_timers(timers)
			, m_interval(interval)
			, m_work(std::make_shared<std::function<void()>>(std::move(work)))
		{
			Queue();
		}

	private:
		void Queue()
		{
			// The queue cannot cancel a single event, so it checks whether this object is still there.
			m_timers.AddEvent([this, weakWork = std::weak_ptr(m_work)]()
			{
				if (const auto work = weakWork.lock())
				{
					(*work)();
					Queue();
				}
			}, m_timers.GetNow() + m_interval);
		}

	private:
		TimerQueue& m_timers;
		GameTime m_interval;
		std::shared_ptr<std::function<void()>> m_work;
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_server/services/operations/shutdown_manager.h"

#include <algorithm>
#include <functional>
#include <vector>

namespace mmo
{
	/// Stands in for the realm's TimerQueue: events run in time order when time is advanced.
	struct FakeTimers
	{
		struct Event
		{
			std::function<void()> callback;
			GameTime time;
		};

		GameTime now = 1000000;
		std::vector<Event> events;

		ShutdownManager::Clock Clock()
		{
			return [this]() { return now; };
		}

		ShutdownManager::Scheduler Scheduler()
		{
			return [this](std::function<void()> callback, const GameTime time) { events.push_back({ std::move(callback), time }); };
		}

		/// Runs every event due up to and including `until`, earliest first.
		void AdvanceTo(const GameTime until)
		{
			while (true)
			{
				const auto next = std::min_element(events.begin(), events.end(),
					[](const Event& a, const Event& b) { return a.time < b.time; });
				if (next == events.end() || next->time > until)
				{
					break;
				}

				const Event event = *next;
				events.erase(next);
				now = std::max(now, event.time);
				event.callback();
			}

			now = until;
		}
	};
}

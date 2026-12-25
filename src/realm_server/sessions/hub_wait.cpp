// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_wait.h"

#include "messaging/message_bus.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace mmo
{
	HubWait::HubWait(const MessageBus& bus, std::function<GameTime()> now)
		: m_bus(bus)
		, m_now(std::move(now))
	{
	}

	void HubWait::WhenReachable(Done done)
	{
		if (m_waiting.empty() && m_bus.AreServicesReachable())
		{
			done(true);
			return;
		}
		m_waiting.push_back({ m_now() + Limit, std::move(done) });
	}

	void HubWait::Update()
	{
		const bool isReachable = m_bus.AreServicesReachable();
		const GameTime now = m_now();
		const auto isStillWaiting = [isReachable, now](const Waiting& entry) { return !isReachable && now < entry.deadline; };

		// Taken out first: whoever is called may ask again.
		const auto firstDone = std::stable_partition(m_waiting.begin(), m_waiting.end(), isStillWaiting);
		std::vector<Waiting> finished(std::make_move_iterator(firstDone), std::make_move_iterator(m_waiting.end()));
		m_waiting.erase(firstDone, m_waiting.end());
		for (const Waiting& entry : finished)
		{
			entry.done(isReachable);
		}
	}
}

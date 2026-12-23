// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_server/messaging/message_bus.h"

#include <deque>
#include <functional>

namespace mmo
{
	/// A message bus whose loop and clock are driven by the test. Every message is written to a packet and
	/// read back, as it is between processes.
	struct MessageBusFixture
	{
		std::deque<std::function<void()>> queue;
		GameTime now = 1000000;
		MessageBus bus{
			[this](std::function<void()> work) { queue.push_back(std::move(work)); },
			[this]() { return now; },
			true };

		/// Runs the loop until nothing is left, including what the handlers send.
		void Deliver()
		{
			while (!queue.empty())
			{
				const std::function<void()> work = std::move(queue.front());
				queue.pop_front();
				work();
			}
		}
	};
}

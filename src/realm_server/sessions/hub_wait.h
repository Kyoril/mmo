// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/constants.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <functional>
#include <vector>

namespace mmo
{
	class MessageBus;

	/// Lets logins wait while the services are away. They come back within seconds as a rule, and a player who only
	/// waits a little longer does not notice.
	class HubWait final : public NonCopyable
	{
	public:
		/// How long a login waits.
		static constexpr GameTime Limit = constants::OneSecond * 30;

		using Done = std::function<void(bool isReachable)>;

	public:
		/// @param now Gets the time of the server.
		explicit HubWait(const MessageBus& bus, std::function<GameTime()> now);

	public:
		/// Goes on when the services can be reached: during this call if they can be now and nobody waits, otherwise with an
		/// Update, in the order of asking.
		/// @param done Called once, with false if the services did not come back in time. Never called after this object is gone.
		void WhenReachable(Done done);

		/// Has to be called about once a second.
		void Update();

	private:
		struct Waiting
		{
			GameTime deadline = 0;
			Done done;
		};

	private:
		const MessageBus& m_bus;
		std::function<GameTime()> m_now;
		std::vector<Waiting> m_waiting;
	};
}

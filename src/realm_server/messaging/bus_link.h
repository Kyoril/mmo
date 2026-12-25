// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "bus_route.h"

#include "base/non_copyable.h"
#include "realm_link/link_session.h"

#include <functional>

namespace mmo
{
	/// Carries the messages of the bus over a link between hub and worker, in both directions.
	class BusLink final : public IBusRoute, public NonCopyable
	{
	public:
		/// Hub and worker cannot do without each other, so they are held for the full time, whatever happened.
		static constexpr LinkHoldTimes HoldTimes{ constants::OneSecond * 30, constants::OneSecond * 30 };

	public:
		/// @param now Gets the current time.
		/// @param received Takes the messages from the other side, each one once and in order.
		explicit BusLink(std::function<GameTime()> now, std::function<void(RemoteMessage message)> received);

		/// @copydoc IBusRoute::Send
		void Send(const RemoteMessage& message) override;

		/// Gets the session, for everything that concerns the connection.
		[[nodiscard]] LinkSession& GetSession() { return m_session; }

		/// @copydoc GetSession
		[[nodiscard]] const LinkSession& GetSession() const { return m_session; }

	private:
		std::function<void(RemoteMessage message)> m_received;
		LinkSession m_session;
	};
}

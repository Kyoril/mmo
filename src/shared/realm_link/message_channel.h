// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/clock.h"
#include "base/non_copyable.h"
#include "base/typedefs.h"

#include <deque>
#include <functional>
#include <optional>
#include <vector>

namespace mmo
{
	/// One side of the conversation with another process. Numbers what is sent and keeps it until the other
	/// side confirmed it, so that a broken connection loses nothing and delivers nothing twice. Knows no
	/// connection itself.
	class MessageChannel final : public NonCopyable
	{
	public:
		/// How much may wait for the other side.
		static constexpr size_t MaxHeldBytes = 64 * 1024 * 1024;

	public:
		/// Takes a message that is about to be sent.
		/// @returns Its number, starting at 1.
		uint64 Add(std::vector<char> payload);

		/// The other side has everything up to a number.
		/// @returns false if no message with this number was sent.
		[[nodiscard]] bool Confirm(uint64 number);

		/// A message arrived.
		/// @returns Whether it is new and has to be delivered, or nothing if one before it is missing.
		[[nodiscard]] std::optional<bool> Receive(uint64 number);

		/// Gets the number of the last message that was taken, 0 if there was none.
		[[nodiscard]] uint64 GetLastSent() const { return m_lastSent; }

		/// Gets the number of the last message that arrived, 0 if there was none.
		[[nodiscard]] uint64 GetLastReceived() const { return m_lastReceived; }

		/// Whether nothing waits for a confirmation.
		[[nodiscard]] bool IsConfirmed() const { return m_held.empty(); }

		/// Calls a function for everything that is not confirmed yet, oldest first.
		void ForEachHeld(const std::function<void(uint64 number, const std::vector<char>& payload)>& callback) const;

		/// The connection is gone. Has no effect while there is none anyway.
		/// @param hold How long the other side may be away.
		void OnDisconnected(GameTime now, GameTime hold);

		/// There is a connection again.
		void OnConnected();

		/// Whether to give the other side up: it was away for too long, or too much waits for it.
		[[nodiscard]] bool IsLost(GameTime now) const;

	private:
		/// What is not confirmed, oldest first. The last one has the number m_lastSent.
		std::deque<std::vector<char>> m_held;
		size_t m_heldBytes = 0;
		uint64 m_lastSent = 0;
		uint64 m_lastReceived = 0;
		
		/// When the other side is given up, if there is no connection.
		std::optional<GameTime> m_lostAt;
	};
}

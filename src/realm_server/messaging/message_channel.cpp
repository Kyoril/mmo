// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "message_channel.h"

#include <utility>

namespace mmo
{
	uint64 MessageChannel::Add(std::vector<char> payload)
	{
		m_heldBytes += payload.size();
		m_held.push_back(std::move(payload));
		return ++m_lastSent;
	}

	bool MessageChannel::Confirm(const uint64 number)
	{
		if (number > m_lastSent)
		{
			return false;
		}

		while (!m_held.empty() && m_lastSent - m_held.size() < number)
		{
			m_heldBytes -= m_held.front().size();
			m_held.pop_front();
		}
		return true;
	}

	std::optional<bool> MessageChannel::Receive(const uint64 number)
	{
		if (number <= m_lastReceived)
		{
			return false;
		}
		if (number != m_lastReceived + 1)
		{
			return std::nullopt;
		}

		m_lastReceived = number;
		return true;
	}

	void MessageChannel::ForEachHeld(const std::function<void(uint64 number, const std::vector<char>& payload)>& callback) const
	{
		uint64 number = m_lastSent - m_held.size();
		for (const std::vector<char>& payload : m_held)
		{
			callback(++number, payload);
		}
	}

	void MessageChannel::OnDisconnected(const GameTime now)
	{
		if (!m_disconnectedSince)
		{
			m_disconnectedSince = now;
		}
	}

	void MessageChannel::OnConnected()
	{
		m_disconnectedSince.reset();
	}

	bool MessageChannel::IsLost(const GameTime now) const
	{
		return m_heldBytes > MaxHeldBytes || (m_disconnectedSince && now >= *m_disconnectedSince + HoldTime);
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "login_attempt_limiter.h"

#include "network/peer_address.h"

namespace mmo
{
	bool LoginAttemptLimiter::IsAllowed(const String& address, const String& account, const GameTime now)
	{
		asio::ip::address peer;
		if (!GetPeer(address, peer))
		{
			return true;
		}

		std::scoped_lock lock{ m_mutex };
		return GetCount({ peer, account }, now) < MaxPerAccount && GetCount({ peer, String() }, now) < MaxPerAddress;
	}

	void LoginAttemptLimiter::OnFailed(const String& address, const String& account, const GameTime now)
	{
		asio::ip::address peer;
		if (!GetPeer(address, peer))
		{
			return;
		}

		std::scoped_lock lock{ m_mutex };
		if (m_failures.size() + 2 > MaxEntries)
		{
			for (auto it = m_failures.begin(); it != m_failures.end();)
			{
				it = now - it->second.firstAt >= Window ? m_failures.erase(it) : std::next(it);
			}

			// Attacked from very many addresses at once, which a limit per address cannot stop anyway.
			if (m_failures.size() + 2 > MaxEntries)
			{
				m_failures.clear();
			}
		}

		Count({ peer, account }, now);
		Count({ peer, String() }, now);
	}

	void LoginAttemptLimiter::OnSucceeded(const String& address, const String& account)
	{
		asio::ip::address peer;
		if (!GetPeer(address, peer))
		{
			return;
		}

		std::scoped_lock lock{ m_mutex };
		m_failures.erase({ peer, account });
	}

	size_t LoginAttemptLimiter::GetEntryCount()
	{
		std::scoped_lock lock{ m_mutex };
		return m_failures.size();
	}

	bool LoginAttemptLimiter::GetPeer(const String& address, asio::ip::address& outPeer)
	{
		asio::error_code error;
		const asio::ip::address parsed = asio::ip::make_address(address, error);
		if (error || IsSharedPeerAddress(parsed))
		{
			return false;
		}

		outPeer = GetPeerKey(parsed);
		return true;
	}

	uint32 LoginAttemptLimiter::GetCount(const Key& key, const GameTime now) const
	{
		const auto it = m_failures.find(key);
		return it == m_failures.end() || now - it->second.firstAt >= Window ? 0 : it->second.count;
	}

	void LoginAttemptLimiter::Count(const Key& key, const GameTime now)
	{
		Failures& failures = m_failures[key];
		if (failures.count == 0 || now - failures.firstAt >= Window)
		{
			failures = { now, 0 };
		}
		++failures.count;
	}
}

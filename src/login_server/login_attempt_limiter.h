// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "base/non_copyable.h"

#include "asio/ip/address.hpp"

#include <map>
#include <mutex>
#include <utility>

namespace mmo
{
	/// Slows down guessing passwords. Failed logins are counted per address and account, and per
	/// address over all accounts. Too many of them make further attempts from that address fail until
	/// the window is over, without checking the password.
	///
	/// An account is never locked for other addresses: that would let anybody lock others out.
	/// Addresses that may stand for many players (see IsSharedPeerAddress) are not limited.
	///
	/// Safe to use from any thread.
	class LoginAttemptLimiter final : public NonCopyable
	{
	public:
		/// Length of the window that starts with the first failed login.
		static constexpr GameTime Window = 10 * 60 * 1000;
		/// Failed logins per window for one account from one address.
		static constexpr uint32 MaxPerAccount = 15;
		/// Failed logins per window from one address over all accounts.
		static constexpr uint32 MaxPerAddress = 60;
		/// Entries kept at most, so that the memory is limited as well.
		static constexpr size_t MaxEntries = 50000;

	public:
		/// Determines whether a login may be tried.
		[[nodiscard]] bool IsAllowed(const String& address, const String& account, GameTime now);

		/// Counts a login with a wrong password or an unknown account.
		void OnFailed(const String& address, const String& account, GameTime now);

		/// Forgets the failed logins of an account from an address after the right password.
		void OnSucceeded(const String& address, const String& account);

		/// Number of entries in memory.
		[[nodiscard]] size_t GetEntryCount();

	private:
		struct Failures
		{
			GameTime firstAt = 0;
			uint32 count = 0;
		};

		/// An empty account stands for all accounts tried from the address.
		using Key = std::pair<asio::ip::address, String>;

		/// Gets the key of an address, or false if it is not limited.
		static bool GetPeer(const String& address, asio::ip::address& outPeer);

		[[nodiscard]] uint32 GetCount(const Key& key, GameTime now) const;
		void Count(const Key& key, GameTime now);

	private:
		std::mutex m_mutex;
		std::map<Key, Failures> m_failures;
	};
}

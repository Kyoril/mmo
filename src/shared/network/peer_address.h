// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include "asio/ip/address.hpp"

namespace mmo
{
	/// Gets what identifies the peer behind an address when connections or attempts are counted per
	/// address. IPv4 addresses mapped into IPv6 count as the IPv4 address they are. Of an IPv6
	/// address only the first 64 bits count, because a single customer usually owns all of the rest.
	inline asio::ip::address GetPeerKey(const asio::ip::address& address)
	{
		if (!address.is_v6())
		{
			return address;
		}

		const asio::ip::address_v6 v6 = address.to_v6();
		if (v6.is_v4_mapped())
		{
			return asio::ip::make_address_v4(asio::ip::v4_mapped, v6);
		}

		asio::ip::address_v6::bytes_type bytes = v6.to_bytes();
		for (size_t i = 8; i < bytes.size(); ++i)
		{
			bytes[i] = 0;
		}
		return asio::ip::address_v6(bytes);
	}

	/// Determines whether many players may stand behind one address: loopback, private and link local
	/// ones. Tests and bots come from there, and so does everybody if a proxy or a container gateway
	/// sits in front of the server. Limits per address must not apply to them.
	inline bool IsSharedPeerAddress(const asio::ip::address& address)
	{
		const asio::ip::address key = GetPeerKey(address);
		if (key.is_v4())
		{
			const uint32 value = key.to_v4().to_uint();
			return (value >> 24) == 127
				|| (value >> 24) == 10
				|| (value >> 20) == 0xAC1	// 172.16.0.0/12
				|| (value >> 16) == 0xC0A8	// 192.168.0.0/16
				|| (value >> 16) == 0xA9FE;	// 169.254.0.0/16
		}

		// The key has lost the lower half, so loopback is looked up in the full address.
		const asio::ip::address_v6 v6 = address.to_v6();
		return v6.is_loopback() || v6.is_link_local() || (v6.to_bytes()[0] & 0xFE) == 0xFC;
	}

	/// How many connections may be open which have not signed in yet. Such a connection costs an
	/// attacker nothing, so without a limit a single machine could use up the server's sockets.
	struct UnauthenticatedLimits
	{
		/// Over all addresses.
		size_t maxTotal = 2000;
		/// Per peer, see GetPeerKey. Does not apply to shared addresses.
		size_t maxPerPeer = 32;
		/// Time to sign in. The official client does so in the first round trips.
		GameTime timeout = 60000;
	};

	/// Counts unauthenticated connections to decide whether one more from an address is accepted.
	class UnauthenticatedCounter final
	{
	public:
		explicit UnauthenticatedCounter(const asio::ip::address& newcomer)
			: m_peer(GetPeerKey(newcomer))
			, m_shared(IsSharedPeerAddress(newcomer))
		{
		}

		/// Adds an existing connection which has not signed in yet.
		void Add(const asio::ip::address& address)
		{
			++m_total;
			m_fromPeer += !m_shared && GetPeerKey(address) == m_peer ? 1 : 0;
		}

		/// Whether the new connection fits in.
		[[nodiscard]] bool Allows(const UnauthenticatedLimits& limits) const
		{
			return m_total < limits.maxTotal && m_fromPeer < limits.maxPerPeer;
		}

	private:
		asio::ip::address m_peer;
		bool m_shared;
		size_t m_total = 0;
		size_t m_fromPeer = 0;
	};
}

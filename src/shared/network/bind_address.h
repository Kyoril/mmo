// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include "asio/ip/address.hpp"

#include <optional>

namespace mmo
{
	/// Reads the address a server listens on from its configuration.
	/// @param text IPv4 address, because mmo::Server opens IPv4 sockets only. Names are not resolved.
	/// @returns the address, or nothing if the text is not an IPv4 address.
	inline std::optional<asio::ip::address> ParseBindAddress(const String& text)
	{
		asio::error_code error;
		const asio::ip::address_v4 address = asio::ip::make_address_v4(text, error);
		if (error)
		{
			return std::nullopt;
		}

		return asio::ip::address(address);
	}
}

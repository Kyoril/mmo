// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// Bytes that went over one or more connections since the program started, without the overhead
	/// of TCP/IP. Not thread-safe: connections that share a counter have to run on one thread.
	struct TrafficCounter
	{
		uint64 sent { 0 };
		uint64 received { 0 };
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	namespace auth
	{
		/// How long a world node keeps the reservation of a character that is to come, in milliseconds.
		/// Realm and world node both count on it.
		constexpr uint32 ReservationLifetimeMs = 30000;
	}
}

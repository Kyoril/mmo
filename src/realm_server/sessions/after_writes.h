// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <functional>

namespace mmo
{
	/// Calls back, never during the call, when everything that was queued for this database key before is written. Another
	/// worker has connections of its own to the database, so it must not be told to read before that. Not called any more
	/// after the database was stopped.
	using AfterWrites = std::function<void(uint64 key, std::function<void()> done)>;
}

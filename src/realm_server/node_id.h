// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// Identifies the connection of a world node, see World::GetNodeId. Unique while the realm runs:
	/// a node that reconnects gets a new id, because it comes back empty. Zero is never used.
	typedef uint64 NodeId;
}

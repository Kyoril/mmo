// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "placement_messages.h"

namespace mmo
{
	class ShardService;

	/// Puts together all world nodes, shards, dungeon instances, limits and login queues.
	[[nodiscard]] ClusterDescription MakeClusterDescription(const ShardService& shards);
}

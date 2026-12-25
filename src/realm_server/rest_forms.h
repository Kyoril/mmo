// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/game.h"
#include "nlohmann/json_fwd.hpp"

#include <map>
#include <optional>

namespace mmo
{
	struct WorkerList;

	/// What a REST request sent as a form.
	using RestForm = std::map<String, String>;

	/// Reads the id of a shard from 'id'.
	/// @returns Nothing if it is missing or not a complete id.
	[[nodiscard]] std::optional<InstanceId> ReadShardId(const RestForm& form);

	/// Reads the id of a row.
	/// @returns Nothing if it is missing or not a number above 0.
	[[nodiscard]] std::optional<uint64> ReadId(const RestForm& form, const String& key);

	/// Reads the seconds the players have from 'countdown'.
	/// @returns ConfiguredCountdown if it is missing, nothing if it is no valid number.
	[[nodiscard]] std::optional<uint32> ReadCountdown(const RestForm& form);

	/// Makes the answer to GET /workers.
	[[nodiscard]] nlohmann::json DescribeWorkers(const WorkerList& list);
}

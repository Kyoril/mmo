// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "rest_forms.h"

#include "services/gate/gate_messages.h"

#include "nlohmann/json.hpp"

#include "services/placement/placement_messages.h"

#include <charconv>

namespace mmo
{
	std::optional<InstanceId> ReadShardId(const RestForm& form)
	{
		const auto it = form.find("id");
		if (it == form.end())
		{
			return std::nullopt;
		}
		const auto id = InstanceId::from_string(it->second);
		return id ? std::optional<InstanceId>(*id) : std::nullopt;
	}

	std::optional<uint64> ReadId(const RestForm& form, const String& key)
	{
		const auto it = form.find(key);
		if (it == form.end())
		{
			return std::nullopt;
		}

		uint64 id = 0;
		const char* const end = it->second.data() + it->second.size();
		const auto [read, error] = std::from_chars(it->second.data(), end, id);
		return error == std::errc() && read == end && id != 0 ? std::optional(id) : std::nullopt;
	}

	std::optional<uint32> ReadCountdown(const RestForm& form)
	{
		const auto it = form.find("countdown");
		if (it == form.end())
		{
			return ConfiguredCountdown;
		}

		uint32 seconds = 0;
		const char* const end = it->second.data() + it->second.size();
		const auto [read, error] = std::from_chars(it->second.data(), end, seconds);
		return error == std::errc() && read == end && seconds != ConfiguredCountdown ? std::optional(seconds) : std::nullopt;
	}

	namespace
	{
		const char* GetStateName(const WorkerState state)
		{
			switch (state)
			{
			case WorkerState::Draining: return "draining";
			case WorkerState::Away: return "away";
			default: return "active";
			}
		}
	}

	nlohmann::json DescribeWorkers(const WorkerList& list)
	{
		nlohmann::json workers = nlohmann::json::array();
		for (const WorkerList::Entry& entry : list.workers)
		{
			workers.push_back({
				{ "id", entry.worker },
				{ "name", entry.name },
				{ "address", entry.load.clientAddress },
				{ "port", entry.load.clientPort },
				{ "state", GetStateName(entry.state) },
				{ "players", entry.load.players },
				{ "maxPlayers", entry.load.maxPlayers }
			});
		}
		return { { "workers", workers } };
	}
}

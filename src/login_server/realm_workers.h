// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/realm_worker_list.h"
#include "base/non_copyable.h"

#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Where a client connects to a realm.
	struct RealmAddress
	{
		String address;
		uint16 port = 0;

		bool operator==(const RealmAddress&) const = default;
	};

	/// The workers of a realm, as it told last. Safe to use from any thread.
	class RealmWorkers final : public NonCopyable
	{
	public:
		/// Takes over what the realm told.
		void Set(std::vector<auth::RealmWorker> workers);

		/// Whether the realm told about workers at all. If not, it is one process.
		[[nodiscard]] bool IsDistributed() const;

		/// Chooses the worker with the most room in proportion to its size, the first of equals. Whoever was sent to a worker
		/// counts as a player of it until the realm tells the next time. A full worker is chosen as well if there is no
		/// other: it refuses the client itself, and somebody may have left.
		/// @param accountId Who asks. Counts once, however often it asks: a client gets the realm list twice with every login.
		/// @returns Nothing if there is no worker that takes players.
		[[nodiscard]] std::optional<RealmAddress> Choose(uint64 accountId);

	private:
		struct Worker
		{
			auth::RealmWorker known;
			uint32 sent = 0;
		};

	private:
		mutable std::mutex m_mutex;
		std::optional<std::vector<Worker>> m_workers;

		/// The worker every account was sent to since the last report.
		std::unordered_map<uint64, size_t> m_sentTo;
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "realm_workers.h"

namespace mmo
{
	void RealmWorkers::Set(std::vector<auth::RealmWorker> workers)
	{
		std::vector<Worker> known;
		known.reserve(workers.size());
		for (auth::RealmWorker& worker : workers)
		{
			known.push_back({ std::move(worker) });
		}

		std::scoped_lock lock{ m_mutex };
		m_workers = std::move(known);
	}

	bool RealmWorkers::IsDistributed() const
	{
		std::scoped_lock lock{ m_mutex };
		return m_workers.has_value();
	}

	std::optional<RealmAddress> RealmWorkers::Choose()
	{
		std::scoped_lock lock{ m_mutex };
		if (!m_workers)
		{
			return std::nullopt;
		}

		Worker* best = nullptr;
		double bestLoad = 0.0;
		for (Worker& worker : *m_workers)
		{
			if (worker.known.maxPlayers == 0)
			{
				continue;
			}

			const double load = (static_cast<double>(worker.known.players) + worker.sent) / worker.known.maxPlayers;
			if (!best || load < bestLoad)
			{
				best = &worker;
				bestLoad = load;
			}
		}
		if (!best)
		{
			return std::nullopt;
		}

		++best->sent;
		return RealmAddress{ best->known.address, best->known.port };
	}
}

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
		m_sentTo.clear();
	}

	bool RealmWorkers::IsDistributed() const
	{
		std::scoped_lock lock{ m_mutex };
		return m_workers.has_value();
	}

	std::optional<RealmAddress> RealmWorkers::Choose(const uint64 accountId)
	{
		std::scoped_lock lock{ m_mutex };
		if (!m_workers)
		{
			return std::nullopt;
		}

		if (const auto sent = m_sentTo.find(accountId); sent != m_sentTo.end())
		{
			const auth::RealmWorker& worker = (*m_workers)[sent->second].known;
			return RealmAddress{ worker.address, worker.port };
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
		m_sentTo.emplace(accountId, best - m_workers->data());
		return RealmAddress{ best->known.address, best->known.port };
	}
}

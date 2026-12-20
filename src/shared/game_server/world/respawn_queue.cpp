// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "respawn_queue.h"

#include <algorithm>

namespace mmo
{
	void RespawnQueue::OnKilled(const uint64 guid, const GameTime now)
	{
		// A creature that was replaced, revived and killed again is still replaced
		if (IsReplaced(guid))
		{
			return;
		}

		// Killed again after a revive nobody told us about: this death counts
		OnRevived(guid);
		m_vacancies.push_back({ guid, now, 0 });
	}

	void RespawnQueue::OnRemoved(const uint64 guid, const GameTime now)
	{
		if (std::erase(m_replacedCorpses, guid) > 0)
		{
			return;
		}

		const auto vacancy = std::find_if(m_vacancies.begin(), m_vacancies.end(), [guid](const Vacancy& candidate)
			{
				return candidate.corpse == guid;
			});
		if (vacancy == m_vacancies.end())
		{
			m_vacancies.push_back({ 0, now, now });
			return;
		}

		vacancy->corpse = 0;
		vacancy->removedAt = now;
	}

	void RespawnQueue::OnRevived(const uint64 guid)
	{
		std::erase_if(m_vacancies, [guid](const Vacancy& vacancy)
			{
				return vacancy.corpse == guid;
			});
	}

	void RespawnQueue::Rebase(const GameTime now)
	{
		for (Vacancy& vacancy : m_vacancies)
		{
			vacancy.diedAt = now;
			vacancy.removedAt = now;
		}
	}

	void RespawnQueue::Clear()
	{
		m_vacancies.clear();
		m_replacedCorpses.clear();
	}

	size_t RespawnQueue::TakeDue(const GameTime now, const GameTime baseDelay, const RespawnPace& pace)
	{
		size_t count = 0;
		for (auto it = m_vacancies.begin(); it != m_vacancies.end();)
		{
			const std::optional<GameTime> due = GetDue(*it, baseDelay, pace);
			if (!due || *due > now)
			{
				++it;
				continue;
			}

			if (it->corpse != 0)
			{
				m_replacedCorpses.push_back(it->corpse);
			}

			it = m_vacancies.erase(it);
			++count;
		}

		return count;
	}

	std::optional<GameTime> RespawnQueue::GetNextDue(const GameTime baseDelay, const RespawnPace& pace) const
	{
		std::optional<GameTime> next;
		for (const Vacancy& vacancy : m_vacancies)
		{
			const std::optional<GameTime> due = GetDue(vacancy, baseDelay, pace);
			if (due && (!next || *due < *next))
			{
				next = due;
			}
		}

		return next;
	}

	std::optional<GameTime> RespawnQueue::GetDue(const Vacancy& vacancy, const GameTime baseDelay, const RespawnPace& pace) const
	{
		if (vacancy.corpse != 0 && (!pace.fromDeath || m_replacedCorpses.size() >= MaxReplacedCorpses))
		{
			return std::nullopt;
		}

		return (pace.fromDeath ? vacancy.diedAt : vacancy.removedAt) + GetRespawnDelay(baseDelay, pace);
	}

	bool RespawnQueue::IsReplaced(const uint64 guid) const
	{
		return std::find(m_replacedCorpses.begin(), m_replacedCorpses.end(), guid) != m_replacedCorpses.end();
	}
}

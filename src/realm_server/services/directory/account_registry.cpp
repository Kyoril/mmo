// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "account_registry.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	AccountRegistry::AccountRegistry(Kick kick)
		: m_kick(std::move(kick))
	{
	}

	void AccountRegistry::Open(const uint64 account, const WorkerId worker, const uint64 connection, Answer answer)
	{
		if (m_closed.contains(account))
		{
			answer(false);
			m_kick(worker, connection, auth::session_kick_reason::AccountDeleted);
			return;
		}

		KickAll(account, auth::session_kick_reason::LoggedInElsewhere);

		std::vector<Session>& sessions = m_accounts[account];
		sessions.push_back({ worker, connection, std::move(answer) });
		if (sessions.size() == 1)
		{
			Complete(sessions.back(), true);
		}
	}

	void AccountRegistry::CloseForGood(const uint64 account, std::function<void()> closed)
	{
		std::vector<std::function<void()>>& waiting = m_closed[account];
		if (!m_accounts.contains(account))
		{
			closed();
			return;
		}

		waiting.push_back(std::move(closed));
		KickAll(account, auth::session_kick_reason::AccountDeleted);
	}

	void AccountRegistry::Close(const uint64 account, const WorkerId worker, const uint64 connection)
	{
		const auto it = m_accounts.find(account);
		if (it == m_accounts.end())
		{
			return;
		}

		std::vector<Session>& sessions = it->second;
		const auto closed = std::ranges::find_if(sessions, [&](const Session& session) { return session.worker == worker && session.connection == connection; });
		if (closed == sessions.end())
		{
			return;
		}

		Complete(*closed, false);
		sessions.erase(closed);
		if (sessions.empty())
		{
			m_accounts.erase(it);
			if (const auto deleted = m_closed.find(account); deleted != m_closed.end())
			{
				for (const std::function<void()>& closed : std::exchange(deleted->second, {}))
				{
					closed();
				}
			}
		}
		else if (sessions.size() == 1)
		{
			Complete(sessions.back(), true);
		}
	}

	void AccountRegistry::KickAll(const uint64 account, const Reason& reason)
	{
		if (const auto it = m_accounts.find(account); it != m_accounts.end())
		{
			for (Session& session : it->second)
			{
				KickSession(session, reason);
			}
		}
	}

	void AccountRegistry::KickSession(Session& session, const Reason& reason) const
	{
		if (!std::exchange(session.isKicked, true))
		{
			Complete(session, false);
			m_kick(session.worker, session.connection, reason);
		}
	}

	void AccountRegistry::Complete(Session& session, const bool isOpen)
	{
		if (const Answer answer = std::exchange(session.answer, nullptr))
		{
			answer(isOpen);
		}
	}
}

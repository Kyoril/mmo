// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "account_registry.h"

#include "base/clock.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	AccountRegistry::AccountRegistry(Kick kick)
		: m_kick(std::move(kick))
	{
	}

	void AccountRegistry::Open(const uint64 account, const WorkerId worker, const uint64 connection, const uint64 verification, Answer answer)
	{
		if (m_closed.contains(account))
		{
			answer(false);
			m_kick(worker, connection, auth::session_kick_reason::AccountDeleted);
			return;
		}

		if (const auto refused = m_refused.find(account); verification != 0 && refused != m_refused.end() && verification <= refused->second.verifiedUpTo)
		{
			answer(false);
			m_kick(worker, connection, refused->second.reason);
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

	void AccountRegistry::Return(const uint64 account, const WorkerId worker, const uint64 connection)
	{
		const bool isClosed = m_closed.contains(account);
		std::vector<Session>& sessions = m_accounts[account];
		sessions.push_back({ worker, connection, nullptr });
		if (isClosed || sessions.size() > 1)
		{
			KickSession(sessions.back(), isClosed ? auth::session_kick_reason::AccountDeleted : auth::session_kick_reason::LoggedInElsewhere);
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

	void AccountRegistry::RemoveWorker(const WorkerId worker)
	{
		std::vector<std::pair<uint64, uint64>> lost;
		for (const auto& [account, sessions] : m_accounts)
		{
			for (const Session& session : sessions)
			{
				if (session.worker == worker)
				{
					lost.emplace_back(account, session.connection);
				}
			}
		}

		for (const auto& [account, connection] : lost)
		{
			Close(account, worker, connection);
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

	void AccountRegistry::RefuseVerified(const uint64 account, const uint64 verifiedUpTo, const Reason& reason, const GameTime now)
	{
		constexpr GameTime remembered = constants::OneMinute;

		while (!m_toForget.empty() && now >= m_toForget.front().second)
		{
			const auto [oldAccount, forgottenAt] = m_toForget.front();
			m_toForget.pop_front();
			if (const auto it = m_refused.find(oldAccount); it != m_refused.end() && it->second.forgottenAt == forgottenAt)
			{
				m_refused.erase(it);
			}
		}

		m_refused[account] = { verifiedUpTo, reason, now + remembered };
		m_toForget.emplace_back(account, now + remembered);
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

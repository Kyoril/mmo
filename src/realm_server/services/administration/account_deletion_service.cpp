// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "account_deletion_service.h"

#include "services/directory/directory_messages.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Administration);
		constexpr Endpoint Directory = Endpoint::Service(ServiceId::Directory);
	}

	AccountDeletionService::AccountDeletionService(MessageBus& bus, AsyncAccountDeletionDatabase& database, Ask ask)
		: m_bus(bus)
		, m_database(database)
		, m_ask(std::move(ask))
	{
		bus.Answer<AskAccountDeletions>(Self, [this](Endpoint, const AskAccountDeletions&, const std::function<void(AccountDeletionsKnown)>& answer) { answer({ GetState() }); });
		bus.Answer<RestartAccountDeletions>(Self, [this](Endpoint, const RestartAccountDeletions&, std::function<void(AccountDeletionsKnown)> answer) { Restart(std::move(answer)); });
	}

	void AccountDeletionService::OnAvailable()
	{
		// While it works, it asks for more at the end anyway.
		if (m_step == Step::Idle || m_step == Step::Asked)
		{
			Continue();
		}
	}

	void AccountDeletionService::OnReceived(const auth::AccountDeletionBatch& batch)
	{
		// It can be the answer to an older question. While idle, it can be the second answer to the last one.
		if ((m_step != Step::Asked && m_step != Step::Idle) || !m_progress || batch.after != *m_progress)
		{
			return;
		}

		m_isBlocked = !batch.isKnown;
		if (m_isBlocked)
		{
			ELOG("The login server does not know account deletion " << m_progress->id << ", which this realm has finished. Its database was replaced or restored from "
				"a backup. No deleted accounts are removed here until this is decided in the admin panel (POST /account-deletions/restart)");
			m_step = Step::Idle;
			return;
		}

		if (batch.entries.empty())
		{
			m_step = Step::Idle;
			m_isUpToDate = true;
			return;
		}

		m_isUpToDate = false;
		m_deletions.assign(batch.entries.begin(), batch.entries.end());
		Continue();
	}

	void AccountDeletionService::Update(const GameTime now)
	{
		m_now = now;
		if ((m_step == Step::Failed || m_step == Step::Asked) && now >= m_retryAt)
		{
			Continue();
		}
	}

	AccountDeletionState AccountDeletionService::GetState() const
	{
		if (m_isBlocked)
		{
			return AccountDeletionState::Blocked;
		}
		return m_isUpToDate ? AccountDeletionState::Done : AccountDeletionState::Working;
	}

	void AccountDeletionService::Continue()
	{
		if (!m_progress)
		{
			LoadProgress();
		}
		else if (m_deletions.empty())
		{
			AskForMore();
		}
		else
		{
			CloseAccount();
		}
	}

	void AccountDeletionService::LoadProgress()
	{
		m_step = Step::Working;
		m_database.asyncRequestKeyedOrFail(database_key::Global,
			[this](const auth::AccountDeletionPosition& progress)
			{
				m_progress = progress;
				Continue();
			},
			[this]() { Fail("the last finished one could not be loaded"); }, &IAccountDeletionDatabase::GetAccountDeletionProgress);
	}

	void AccountDeletionService::AskForMore()
	{
		m_step = Step::Asked;
		m_retryAt = m_now + RetryDelay;
		m_ask(*m_progress);
	}

	void AccountDeletionService::CloseAccount()
	{
		m_step = Step::Working;
		m_bus.Request(Self, Directory, mmo::CloseAccount{ m_deletions.front().accountId }, [this](const std::optional<AccountClosed>& answer)
		{
			if (answer)
			{
				ListCharacters();
			}
			else
			{
				Fail("its sessions are still there");
			}
		}, CloseLimit);
	}

	void AccountDeletionService::ListCharacters()
	{
		const uint64 account = m_deletions.front().accountId;
		m_database.asyncRequestKeyedOrFail(account,
			[this](const std::vector<uint64>& characters) { PurgeCharacter(std::make_shared<const std::vector<uint64>>(characters), 0); },
			[this]() { Fail("its characters could not be read"); }, &IAccountDeletionDatabase::ListCharactersOfAccount, account);
	}

	void AccountDeletionService::PurgeCharacter(const Characters& characters, const size_t index)
	{
		if (index >= characters->size())
		{
			FinishDeletion();
			return;
		}

		const std::vector<WorkerId> workers = m_bus.GetWorkers();
		if (workers.empty())
		{
			Fail("the realm has no worker");
			return;
		}

		m_bus.Request(Self, Endpoint::Worker(workers.front()), ChangeCharacter{ CharacterAction::Purge, characters->at(index), String(), true },
			[this, characters, index](const std::optional<CharacterChanged>& answer)
			{
				if (answer && (answer->result == CharacterChangeResult::Done || answer->result == CharacterChangeResult::NotFound))
				{
					PurgeCharacter(characters, index + 1);
				}
				else
				{
					Fail("a character is busy or could not be removed");
				}
			}, CharacterChangeLimit);
	}

	void AccountDeletionService::FinishDeletion()
	{
		const auth::AccountDeletion deletion = m_deletions.front();
		m_database.asyncRequestKeyed(deletion.accountId, [this, deletion](const bool success)
		{
			if (!success)
			{
				Fail("that it is finished could not be stored");
				return;
			}

			ILOG("Removed everything of the deleted account " << deletion.accountId);
			m_progress = deletion.position;
			m_deletions.pop_front();
			Continue();
		}, &IAccountDeletionDatabase::FinishAccountDeletion, deletion);
	}

	void AccountDeletionService::Fail(const char* const what)
	{
		WLOG("Removing deleted accounts" << (m_deletions.empty() ? String() : " (now account " + std::to_string(m_deletions.front().accountId) + ")")
			<< " is tried again in a minute: " << what);
		m_step = Step::Failed;
		m_retryAt = m_now + RetryDelay;
	}

	void AccountDeletionService::Restart(std::function<void(AccountDeletionsKnown)> answer)
	{
		if (!m_isBlocked || m_step == Step::Working)
		{
			answer({ GetState() });
			return;
		}

		m_step = Step::Working;
		m_database.asyncRequestKeyed(database_key::Global, [this, answer = std::move(answer)](const bool success)
		{
			if (success)
			{
				WLOG("The list of deleted accounts is worked through from the beginning");
				m_isBlocked = false;
				m_progress = auth::AccountDeletionPosition();
				Continue();
			}
			else
			{
				m_step = Step::Idle;
			}
			answer({ GetState() });
		}, &IAccountDeletionDatabase::ResetAccountDeletionProgress);
	}
}

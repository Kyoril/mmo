// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "administration_messages.h"
#include "database.h"
#include "messaging/message_bus.h"

#include "auth_protocol/account_deletion.h"
#include "base/constants.h"
#include "base/non_copyable.h"

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace mmo
{
	/// Removes everything that belongs to accounts the login server deleted, in the order of its list. What is finished is
	/// stored, so nothing is missed while the realm is offline.
	class AccountDeletionService final : public NonCopyable
	{
	public:
		/// How long to wait before something that failed is tried again.
		static constexpr GameTime RetryDelay = constants::OneMinute;

		/// How long the sessions of an account may take to go.
		static constexpr GameTime CloseLimit = 15 * constants::OneSecond;

		/// Asks the login server for the deletions after a position. The answer comes with OnReceived.
		using Ask = std::function<bool(const auth::AccountDeletionPosition& last)>;

	public:
		explicit AccountDeletionService(MessageBus& bus, AsyncAccountDeletionDatabase& database, Ask ask);

	public:
		/// The login server may have deletions this realm does not know.
		void OnAvailable();

		/// The login server answered.
		void OnReceived(const auth::AccountDeletionBatch& batch);

		/// Tries again what failed. To be called every second.
		void Update(GameTime now);

	private:
		enum class Step : uint8
		{
			/// Nothing to do, or nothing asked yet.
			Idle,

			/// The login server was asked.
			Asked,

			/// Waits for the database or for others in the realm.
			Working,

			/// Something failed.
			Failed
		};

		using Characters = std::shared_ptr<const std::vector<uint64>>;

	private:
		[[nodiscard]] AccountDeletionState GetState() const;

		/// Goes on with the first deletion, or asks for more.
		void Continue();
		void LoadProgress();
		void AskForMore();
		void CloseAccount();
		void ListCharacters();
		void PurgeCharacter(const Characters& characters, size_t index);
		void FinishDeletion();
		void Fail(const char* what);
		void Restart(std::function<void(AccountDeletionsKnown)> answer);

	private:
		MessageBus& m_bus;
		AsyncAccountDeletionDatabase& m_database;
		Ask m_ask;
		Step m_step = Step::Idle;
		bool m_isBlocked = false;

		/// Whether the login server ever said that there is nothing left.
		bool m_isUpToDate = false;

		/// The last finished deletion. Nothing until it is loaded.
		std::optional<auth::AccountDeletionPosition> m_progress;

		/// What is left of the last batch.
		std::deque<auth::AccountDeletion> m_deletions;
		GameTime m_now = 0;
		GameTime m_retryAt = 0;
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "auth_protocol/auth_protocol.h"
#include "base/non_copyable.h"
#include "messaging/endpoint.h"

#include <deque>
#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mmo
{
	/// Allows one session per account. A newer session makes all older ones go and has to wait until they are gone.
	class AccountRegistry final : public NonCopyable
	{
	public:
		using Reason = std::optional<auth::SessionKickReason>;

		/// Asks a worker to end a session. Close has to follow.
		using Kick = std::function<void(WorkerId worker, uint64 connection, const Reason& reason)>;

		/// @param isOpen false if the session has to go itself.
		using Answer = std::function<void(bool isOpen)>;

		explicit AccountRegistry(Kick kick);

	public:
		/// A verified client wants to use an account.
		/// @param verification Tells whether it was verified before a kick, see RefuseVerified. 0 for none.
		/// @param answer Called once, as soon as the session is the only one of the account or will never be.
		void Open(uint64 account, WorkerId worker, uint64 connection, uint64 verification, Answer answer);

		/// A worker of the last hub has this session. If the account has one already, or is deleted, it is kicked.
		void Return(uint64 account, WorkerId worker, uint64 connection);

		/// The account was deleted: its sessions are made to go, and so is every session that is opened later.
		/// @param closed Called once, as soon as it has none.
		void CloseForGood(uint64 account, std::function<void()> closed);

		/// A session is over, whether it was open or still waiting. Ignored if it is not known.
		void Close(uint64 account, WorkerId worker, uint64 connection);

		/// A worker is lost, and with it its sessions.
		void RemoveWorker(WorkerId worker);

		/// Makes every session of an account go.
		void KickAll(uint64 account, const Reason& reason);

		/// Sessions that were verified up to this number are kicked as soon as they are opened. Forgotten after a while: a worker
		/// opens a session right after it was verified.
		void RefuseVerified(uint64 account, uint64 verifiedUpTo, const Reason& reason, GameTime now);

	private:
		struct Session
		{
			WorkerId worker = 0;
			uint64 connection = 0;

			/// Empty once it was called.
			Answer answer;
			bool isKicked = false;
		};

		struct Refused
		{
			uint64 verifiedUpTo = 0;
			Reason reason;
			GameTime forgottenAt = 0;
		};

	private:
		void KickSession(Session& session, const Reason& reason) const;

		static void Complete(Session& session, bool isOpen);

	private:
		Kick m_kick;

		/// By account, oldest first. Only the last one can be waiting without having been kicked.
		std::unordered_map<uint64, std::vector<Session>> m_accounts;

		/// Deleted accounts, each with who waits until its sessions are gone.
		std::unordered_map<uint64, std::vector<std::function<void()>>> m_closed;

		/// By account.
		std::unordered_map<uint64, Refused> m_refused;

		/// What to forget next: account and time. A later kick of the same account has an entry of its own.
		std::deque<std::pair<uint64, GameTime>> m_toForget;
	};
}

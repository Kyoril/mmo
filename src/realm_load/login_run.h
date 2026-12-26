// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "load_options.h"
#include "load_statistics.h"

#include "asio/io_service.hpp"
#include "asio/steady_timer.hpp"
#include "base/non_copyable.h"

#include <memory>
#include <vector>

namespace mmo
{
	class BotLoginConnector;

	/// Logs players in at the login server with their passwords, at a fixed rate, whether it keeps up or not. Everybody leaves as soon as
	/// the list of realms has arrived.
	class LoginRun final : public NonCopyable
	{
	public:
		explicit LoginRun(asio::io_service& io, const LoadOptions& options);
		~LoginRun() override;

	public:
		/// Begins. The run stops the io service when it is over.
		void Start();

		/// Gets the exit code of the program: 0 if the run counts.
		[[nodiscard]] int GetExitCode() const { return m_exitCode; }

	private:
		/// One of the accounts, which logs in again and again.
		struct Account
		{
			/// Exists while a login is under way.
			std::shared_ptr<BotLoginConnector> connector;

			/// When the login was due.
			GameTime since = 0;
		};

	private:
		void ScheduleTick();
		void Tick();
		void Login(GameTime due);

		/// @param failure What went wrong, or empty.
		void OnFinished(uint32 account, const String& failure);
		void DropLate(GameTime now);
		void Finish();

	private:
		asio::io_service& m_io;
		const LoadOptions& m_options;
		asio::steady_timer m_timer;
		LoginReport m_report;
		std::vector<Account> m_accounts;
		uint32 m_next = 0;
		size_t m_open = 0;
		GameTime m_start = 0;
		bool m_isMeasured = false;
		bool m_isDone = false;
		int m_exitCode = 1;
	};
}

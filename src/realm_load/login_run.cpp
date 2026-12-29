// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "login_run.h"
#include "load_identity.h"

#include "asio/post.hpp"
#include "base/clock.h"
#include "bot_core/bot_login_connector.h"

#include <iostream>

namespace mmo
{
	namespace
	{
		constexpr auto TickInterval = std::chrono::milliseconds(5);

		/// How long a login may take before it counts as failed.
		constexpr GameTime AnswerLimit = 10 * constants::OneSecond;

		/// run.ps1 reads the processor time of the server after the measurement.
		constexpr GameTime MinFinishTime = 2 * constants::OneSecond;
	}

	LoginRun::LoginRun(asio::io_service& io, const LoadOptions& options)
		: m_io(io)
		, m_options(options)
		, m_timer(io)
		, m_accounts(options.clients)
	{
		m_report.loginsPerSecond = options.loginsPerSecond;
	}

	LoginRun::~LoginRun() = default;

	void LoginRun::Start()
	{
		m_start = GetAsyncTimeMs();
		std::cout << "MEASURING" << std::endl;
		ScheduleTick();
	}

	void LoginRun::ScheduleTick()
	{
		m_timer.expires_after(TickInterval);
		m_timer.async_wait([this](const asio::error_code& error)
		{
			if (!error && !m_isDone)
			{
				Tick();
				ScheduleTick();
			}
		});
	}

	void LoginRun::Tick()
	{
		const GameTime now = GetAsyncTimeMs();
		const GameTime end = m_start + m_options.seconds * constants::OneSecond;
		for (;;)
		{
			const GameTime due = m_start + m_report.started * constants::OneSecond / m_options.loginsPerSecond;
			if (due > now || due >= end)
			{
				break;
			}
			Login(due);
		}

		DropLate(now);
		if (now >= end && !m_isMeasured)
		{
			m_isMeasured = true;
			m_report.duration = now - m_start;
			std::cout << "MEASURED" << std::endl;
		}
		if (now >= end + MinFinishTime && m_open == 0)
		{
			Finish();
		}
	}

	void LoginRun::Login(const GameTime due)
	{
		++m_report.started;
		m_report.scheduleDelay.Add(GetAsyncTimeMs() - due);

		// A second login of the same account would end the first one.
		const uint32 index = m_next;
		Account& account = m_accounts[index];
		if (account.connector)
		{
			++m_report.failures["every account is still logging in"];
			return;
		}
		m_next = (m_next + 1) % static_cast<uint32>(m_accounts.size());

		++m_open;
		account.since = due;
		account.connector = std::make_shared<BotLoginConnector>(m_io, m_options.login.host, m_options.login.port);
		account.connector->UseAnyKey();
		account.connector->AuthenticationResult.connect([this, index](const auth::AuthResult result)
		{
			if (result != auth::AuthResult::Success)
			{
				OnFinished(index, "refused with code " + std::to_string(static_cast<int>(result)));
			}
		});

		// The login server sends the list on its own after the proof.
		account.connector->RealmListUpdated.connect([this, index]() { OnFinished(index, {}); });
		account.connector->Connect(load_identity::GetAccountName(index), load_identity::AccountPassword);
	}

	void LoginRun::OnFinished(const uint32 index, const String& failure)
	{
		Account& account = m_accounts[index];
		if (!account.connector)
		{
			return;
		}

		if (failure.empty())
		{
			m_report.login.Add(GetAsyncTimeMs() - account.since);
		}
		else
		{
			++m_report.failures[failure];
		}
		--m_open;

		// Without this every closed connection keeps its port for a while, and there are not enough of them.
		asio::error_code error;
		account.connector->getSocket().set_option(asio::socket_base::linger(true, 0), error);

		// It is still at work, this comes from one of its signals. The read that waits for more would keep the connection open.
		asio::post(m_io, [connector = std::move(account.connector)]()
		{
			connector->resetListener();
			asio::error_code error;
			connector->getSocket().close(error);
		});
		account.connector.reset();
	}

	void LoginRun::DropLate(const GameTime now)
	{
		for (uint32 i = 0; i < m_accounts.size(); ++i)
		{
			if (m_accounts[i].connector && now >= m_accounts[i].since + AnswerLimit)
			{
				OnFinished(i, "not answered in time");
			}
		}
	}

	void LoginRun::Finish()
	{
		m_isDone = true;
		m_exitCode = Publish(m_report, m_options.reportFile) ? 0 : 2;
		m_io.stop();
	}
}

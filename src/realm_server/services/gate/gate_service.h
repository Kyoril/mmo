// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "gate_messages.h"

#include "messaging/message_bus.h"

#include "auth_protocol/auth_protocol.h"
#include "auth_protocol/realm_worker_list.h"
#include "base/big_number.h"
#include "base/non_copyable.h"
#include "base/signal.h"

#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace mmo
{
	/// What the gate needs from the connection to the login server.
	class ILoginServer
	{
	public:
		virtual ~ILoginServer() = default;

		/// @param isVerified If not set, the other parameters mean nothing.
		using Verified = std::function<void(bool isVerified, uint64 account, uint8 gmLevel, const BigNumber& sessionKey, const std::vector<String>& features)>;

		/// Asks whether a client is who it says it is.
		/// @param verified Called once, also if the connection is lost.
		/// @returns false if there is no connection to ask over. Then @p verified is not called.
		[[nodiscard]] virtual bool Verify(const VerifySession& request, Verified verified) = 0;
	};

	/// Where clients come in: verifies them for the workers, and knows how full each worker is.
	class GateService final : public NonCopyable
	{
	public:
		/// Whether a worker is connected right now.
		using IsWorkerConnected = std::function<bool(WorkerId worker)>;

		/// @param loginServer Has to outlive the service.
		/// @param isConnected Not needed in a realm that is one process.
		explicit GateService(MessageBus& bus, ILoginServer& loginServer, IsWorkerConnected isConnected = nullptr);

	public:
		/// Fired with all workers players can connect to.
		signal<void(const std::vector<auth::RealmWorker>& workers)> workersChanged;

	public:
		/// A worker is there.
		/// @param name The name it logged in with, empty for the only process of a realm.
		void AddWorker(WorkerId worker, String name);

		/// A worker is gone, with its players.
		void RemoveWorker(WorkerId worker);

		/// The login server wants every session of an account to end that it has verified so far.
		void OnAccountKicked(uint64 account, std::optional<auth::SessionKickReason> reason);

		/// The realm is logged in at the login server. Until the first time clients wait for that.
		void OnLoggedIn();

		/// Fires workersChanged if something has changed, but not more than once a second. To be called regularly.
		void Update();

		/// Fires workersChanged now. For a login server that knows nothing yet.
		void ReportWorkers();

		/// Gets the number of players on all workers.
		[[nodiscard]] uint32 GetPlayerCount() const;

	private:
		struct Worker
		{
			String name;
			WorkerLoad load;
			bool isDraining = false;
		};

	private:
		/// @returns false if there is no login server to ask.
		[[nodiscard]] bool Verify(const VerifySession& request, const std::function<void(SessionVerified)>& answer);
		[[nodiscard]] WorkerState GetState(WorkerId id, const Worker& worker) const;
		[[nodiscard]] std::vector<auth::RealmWorker> GetWorkersForPlayers() const;
		[[nodiscard]] WorkerOrderResult SetDraining(WorkerId id, bool isDraining);

	private:
		struct WaitingClient
		{
			VerifySession request;
			std::function<void(SessionVerified)> answer;
			GameTime deadline = 0;
		};

	private:
		MessageBus& m_bus;
		ILoginServer& m_loginServer;
		IsWorkerConnected m_isConnected;
		std::map<WorkerId, Worker> m_workers;

		/// Whether the login server was there since the start.
		bool m_wasLoggedIn = false;

		/// Clients that came before that.
		std::vector<WaitingClient> m_waiting;

		/// Number of the last client that was verified.
		uint64 m_lastVerification = 0;

		/// What was told last.
		std::vector<auth::RealmWorker> m_reported;
		GameTime m_lastReport = 0;
	};
}

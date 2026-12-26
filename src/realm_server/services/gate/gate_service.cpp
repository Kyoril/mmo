// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "gate_service.h"

#include "services/directory/directory_messages.h"

#include "log/default_log_levels.h"

#include <utility>

namespace mmo
{
	namespace
	{
		constexpr Endpoint Self = Endpoint::Service(ServiceId::Gate);
	}

	GateService::GateService(MessageBus& bus, ILoginServer& loginServer, IsWorkerConnected isConnected)
		: m_bus(bus)
		, m_loginServer(loginServer)
		, m_isConnected(std::move(isConnected))
	{
		bus.Answer<VerifySession>(Self, [this](Endpoint, const VerifySession& request, const std::function<void(SessionVerified)>& answer)
		{
			if (Verify(request, answer))
			{
				return;
			}
			if (m_wasLoggedIn)
			{
				answer({ VerifyResult::Unavailable });
				return;
			}

			// The hub has just started. The clients whose worker is waiting for it come before the login server has let it in.
			std::erase_if(m_waiting, [now = m_bus.GetNow()](const WaitingClient& client) { return now >= client.deadline; });
			m_waiting.push_back({ request, answer, m_bus.GetNow() + VerifyLimit });
		});
		bus.Handle<WorkerLoad>(Self, [this](const Endpoint sender, const WorkerLoad& load)
		{
			if (const auto worker = m_workers.find(sender.GetWorker()); worker != m_workers.end())
			{
				worker->second.load = load;
			}
		});
		bus.Answer<ListWorkers>(Self, [this](Endpoint, const ListWorkers&, const std::function<void(WorkerList)>& answer)
		{
			WorkerList list;
			for (const auto& [id, worker] : m_workers)
			{
				list.workers.push_back({ id, worker.name, worker.load, GetState(id, worker) });
			}
			answer(std::move(list));
		});
		bus.Answer<DrainWorker>(Self, [this](Endpoint, const DrainWorker& request, const std::function<void(WorkerOrderResult)>& answer) { answer(SetDraining(request.worker, true)); });
		bus.Answer<KeepWorker>(Self, [this](Endpoint, const KeepWorker& request, const std::function<void(WorkerOrderResult)>& answer) { answer(SetDraining(request.worker, false)); });
	}

	void GateService::AddWorker(const WorkerId worker, String name)
	{
		m_workers[worker] = { std::move(name) };
	}

	void GateService::RemoveWorker(const WorkerId worker)
	{
		m_workers.erase(worker);
	}

	void GateService::OnAccountKicked(const uint64 account, const std::optional<auth::SessionKickReason> reason)
	{
		KickAccount kick{ account };
		kick.verifiedUpTo = m_lastVerification;
		if (reason)
		{
			kick.hasReason = true;
			kick.reason = static_cast<uint8>(*reason);
		}
		m_bus.Send(Self, Endpoint::Service(ServiceId::Directory), kick);
	}

	bool GateService::Verify(const VerifySession& request, const std::function<void(SessionVerified)>& answer)
	{
		return m_loginServer.Verify(request,
			[this, answer](const bool isVerified, const uint64 account, const uint8 gmLevel, const BigNumber& sessionKey, const std::vector<String>& features)
			{
				if (!isVerified)
				{
					answer({ VerifyResult::Refused });
					return;
				}
				answer({ VerifyResult::Verified, account, gmLevel, sessionKey.asByteArray(), features, ++m_lastVerification });
			});
	}

	void GateService::OnLoggedIn()
	{
		m_wasLoggedIn = true;
		for (const WaitingClient& client : std::exchange(m_waiting, {}))
		{
			if (m_bus.GetNow() < client.deadline && !Verify(client.request, client.answer))
			{
				client.answer({ VerifyResult::Unavailable });
			}
		}
		ReportWorkers();
	}

	void GateService::Update()
	{
		if (m_bus.GetNow() >= m_lastReport + constants::OneSecond && GetWorkersForPlayers() != m_reported)
		{
			ReportWorkers();
		}
	}

	void GateService::ReportWorkers()
	{
		m_reported = GetWorkersForPlayers();
		m_lastReport = m_bus.GetNow();
		workersChanged(m_reported);
	}

	WorkerState GateService::GetState(const WorkerId id, const Worker& worker) const
	{
		if (m_isConnected && !m_isConnected(id))
		{
			return WorkerState::Away;
		}
		return worker.isDraining ? WorkerState::Draining : WorkerState::Active;
	}

	WorkerOrderResult GateService::SetDraining(const WorkerId id, const bool isDraining)
	{
		const auto it = m_workers.find(id);
		if (it == m_workers.end())
		{
			return { WorkerOrderResult::Unknown };
		}
		if (it->second.name.empty())
		{
			return { WorkerOrderResult::OwnProcess };
		}
		it->second.isDraining = isDraining;
		ILOG("Worker " << it->second.name << " (" << id << ") gets " << (isDraining ? "no new players" : "players again"));
		return { WorkerOrderResult::Done };
	}

	std::vector<auth::RealmWorker> GateService::GetWorkersForPlayers() const
	{
		std::vector<auth::RealmWorker> workers;
		for (const auto& [id, worker] : m_workers)
		{
			if (!worker.load.clientAddress.empty() && GetState(id, worker) == WorkerState::Active)
			{
				workers.push_back({ worker.load.clientAddress, worker.load.clientPort, worker.load.players, worker.load.maxPlayers });
			}
		}
		return workers;
	}

	uint32 GateService::GetPlayerCount() const
	{
		uint32 count = 0;
		for (const auto& [id, worker] : m_workers)
		{
			count += worker.load.players;
		}
		return count;
	}
}

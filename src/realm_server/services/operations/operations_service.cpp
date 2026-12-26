// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "operations_service.h"

#include "game/shutdown_countdown.h"
#include "log/default_log_levels.h"

#include <utility>
#include <ctime>
#include <memory>
#include <vector>

namespace mmo
{
	OperationsService::OperationsService(MessageBus& bus, AsyncMOTDDatabase& database, IRealmNodes& nodes, String realmName, HubRecords& records, ShutdownManager::Clock clock, ShutdownManager::Scheduler scheduler,
		TimeOfDayManager::SystemTimeOfDayProvider systemTimeOfDay, std::function<uint64()> systemSeconds)
		: m_bus(bus)
		, m_nodes(nodes)
		, m_realmName(std::move(realmName))
		, m_records(records)
		, m_systemSeconds(systemSeconds ? std::move(systemSeconds) : []() { return static_cast<uint64>(std::time(nullptr)); })
		, m_motd(database)
		, m_timeOfDay(std::move(systemTimeOfDay))
		, m_shutdown(std::move(clock), std::move(scheduler))
		, m_motdChanged(m_motd.motdChanged.connect([this](const String& text) { m_bus.Publish(Self, MotdChanged{ text }); }))
		, m_timeOfDayChanged(m_timeOfDay.timeOfDayChanged.connect([this](const GameTime timeOfDay, const uint32 transitionMs)
		{
			m_nodes.SendTimeOfDay(timeOfDay, transitionMs);
			m_bus.Publish(Self, TimeOfDayChanged{ timeOfDay });
		}))
		, m_announced(m_shutdown.announce.connect([this](const uint32 seconds) { m_bus.Publish(Self, ShutdownAnnounced{ seconds }); }))
		, m_shutdownDue(m_shutdown.shutdownDue.connect([this]() { Stop(); }))
	{
		m_bus.Answer<AskRealmState>(Self, [this](Endpoint, const AskRealmState&, const std::function<void(RealmStateKnown)>& answer) { answer(Describe()); });
		m_bus.Answer<SetMotd>(Self, [this](Endpoint, const SetMotd& request, const std::function<void(MotdStored)>& answer)
		{
			m_motd.SetMessageOfTheDay(request.text, [answer](const bool isStored) { answer({ isStored }); });
		});
		m_bus.Answer<ChangeTimeOfDay>(Self, [this](Endpoint, const ChangeTimeOfDay& request, const std::function<void(RealmStateKnown)>& answer)
		{
			if (request.isReset != 0)
			{
				m_timeOfDay.Reset(request.transitionMs);
				m_records.SetTimeOffset(std::nullopt);
			}
			else
			{
				m_timeOfDay.SetTimeOfDay(request.timeOfDay, request.transitionMs);
				m_records.SetTimeOffset(m_timeOfDay.GetOffset());
			}
			answer(Describe());
		});
		m_bus.Answer<ScheduleShutdown>(Self, [this](Endpoint, const ScheduleShutdown& request, const std::function<void(ShutdownOrdered)>& answer)
		{
			const ShutdownState before = GetShutdownState();
			const bool isPossible = before != ShutdownState::ShuttingDown && request.seconds <= MaxShutdownDelaySeconds;

			// First, because without a delay everything ends right after this.
			answer({ isPossible, before });
			if (isPossible)
			{
				m_shutdown.Schedule(request.seconds);
				m_records.SetShutdown(m_systemSeconds() + request.seconds);
			}
		});
		m_bus.Answer<CancelRealmShutdown>(Self, [this](Endpoint, const CancelRealmShutdown&, const std::function<void(ShutdownOrdered)>& answer)
		{
			const ShutdownState before = GetShutdownState();
			const bool isCancelled = m_shutdown.Cancel();
			if (isCancelled)
			{
				m_records.SetShutdown(0);
			}
			answer({ isCancelled, before });
		});
		m_bus.Answer<SwitchSubsystem>(Self, [this](Endpoint, const SwitchSubsystem& request, const std::function<void(SubsystemSwitchedDone)>& answer)
		{
			answer({ Switch(request.id, request.isEnabled != 0) });
		});
		Restore(m_records.GetLastState());
	}

	void OperationsService::Restore(const HubStateData& last)
	{
		if (last.isTimeChanged)
		{
			m_timeOfDay.Restore(last.timeOffset);
		}
		for (const auto& [subsystem, isEnabled] : last.switches)
		{
			if (subsystem < game::subsystem::Count_)
			{
				m_switches[static_cast<game::Subsystem>(subsystem)] = isEnabled;
			}
		}
		if (last.shutdownAt != 0)
		{
			const uint64 now = m_systemSeconds();
			m_shutdown.Resume(last.shutdownAt > now ? (last.shutdownAt - now) * constants::OneSecond : 0);
			ILOG("The shutdown of the realm goes on, " << m_shutdown.GetRemainingSeconds() << " seconds are left");
		}
	}

	void OperationsService::Open()
	{
		m_isOpen = true;
		if (std::exchange(m_isStopDue, false))
		{
			Stop();
		}
	}

	void OperationsService::OnNodeReady(const NodeId node)
	{
		m_nodes.SendTimeOfDayTo(node, m_timeOfDay.GetTimeOfDay());
		for (const auto& [subsystem, isEnabled] : m_switches)
		{
			if (game::GetSubsystemOwner(subsystem) == game::subsystem_owner::World)
			{
				m_nodes.SwitchSubsystemOf(node, subsystem, isEnabled);
			}
		}
	}

	void OperationsService::StopNow()
	{
		m_shutdown.Schedule(0);
	}

	RealmStateKnown OperationsService::Describe() const
	{
		RealmStateKnown state;
		state.name = m_realmName;
		state.motd = m_motd.GetMessageOfTheDay();
		state.timeOfDay = m_timeOfDay.GetTimeOfDay();
		state.systemTimeOfDay = m_timeOfDay.GetSystemTimeOfDay();
		state.offset = m_timeOfDay.GetOffset();
		state.isTimeOverridden = m_timeOfDay.IsOverridden();
		state.shutdown = GetShutdownState();
		state.remainingSeconds = m_shutdown.GetRemainingSeconds();
		for (const auto& [subsystem, isEnabled] : m_switches)
		{
			state.switches.push_back({ static_cast<uint8>(subsystem), isEnabled });
		}
		return state;
	}

	ShutdownState OperationsService::GetShutdownState() const
	{
		if (m_shutdown.IsShuttingDown())
		{
			return ShutdownState::ShuttingDown;
		}
		return m_shutdown.IsPending() ? ShutdownState::Pending : ShutdownState::None;
	}

	bool OperationsService::Switch(const uint8 id, const bool isEnabled)
	{
		if (id >= game::subsystem::Count_)
		{
			return false;
		}

		const auto subsystem = static_cast<game::Subsystem>(id);
		ILOG("Subsystem " << game::GetSubsystemName(id) << (isEnabled ? " enabled" : " disabled") << " realm-wide");
		if (game::GetSubsystemOwner(subsystem) == game::subsystem_owner::World)
		{
			m_switches[subsystem] = isEnabled;
			m_records.SetSwitch(id, isEnabled);
			m_nodes.SwitchSubsystem(subsystem, isEnabled);
			return true;
		}

		// What the realm owns is on until somebody switches it off.
		const auto [entry, isNew] = m_switches.try_emplace(subsystem, true);
		if (entry->second != isEnabled)
		{
			entry->second = isEnabled;
			m_records.SetSwitch(id, isEnabled);
			m_bus.Publish(Self, SubsystemSwitched{ id, isEnabled });
		}
		return true;
	}

	void OperationsService::Stop()
	{
		if (!m_isOpen)
		{
			m_isStopDue = true;
			return;
		}

		// Whoever starts next must neither wait for anybody nor end again.
		m_records.Forget();
		ILOG("Realm shutdown is due, logging everybody out");
		stopping();

		// The saves of the logout travel to the nodes and the database before the order to end.
		const std::vector<WorkerId> workers = m_bus.GetWorkers();
		if (workers.empty())
		{
			StopNodes();
			return;
		}

		const auto remaining = std::make_shared<size_t>(workers.size());
		for (const WorkerId worker : workers)
		{
			m_bus.Request<StopSessions>(Self, Endpoint::Worker(worker), {}, [this, worker, remaining](const std::optional<SessionsStopped>& answer)
			{
				if (!answer)
				{
					WLOG("Worker " << worker << " did not confirm that its players are logged out, stopping the world nodes anyway");
				}

				if (--*remaining == 0)
				{
					StopNodes();
				}
			});
		}
	}

	void OperationsService::StopNodes()
	{
		m_nodes.StopAll();
		nodesStopped();
	}
}

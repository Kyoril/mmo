// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "hub_run.h"
#include "load_identity.h"

#include "asio/post.hpp"
#include "base/clock.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <iostream>

namespace mmo
{
	namespace
	{
		constexpr auto TickInterval = std::chrono::milliseconds(10);
		constexpr GameTime ConnectLimit = constants::OneMinute;

		/// How long a player may be on its way before it counts as lost.
		constexpr GameTime TravelLimit = 15 * constants::OneSecond;

		/// How long a player stays away on a relog, and after its session was lost.
		constexpr GameTime ReloginDelay = constants::OneSecond;
		constexpr GameTime SettleTime = 10 * constants::OneSecond;

		/// run.ps1 reads the processor time of the tool after the measurement, so the tool has to live on for a moment.
		constexpr GameTime MinFinishTime = 2 * constants::OneSecond;

		/// 99 % of the actions start within this time: the answers of the hub have to come within 50 ms, and are measured by this same thread.
		constexpr GameTime MaxLateness = 50;

		/// Numbers no real map has.
		constexpr uint32 FirstMadeUpMap = 9001;

		LoadProfile MakeProfile(LoadProfile profile)
		{
			// These go to the database, to the node or from worker to worker, never through the hub.
			profile[LoadAction::Save] = 0;
			profile[LoadAction::GroupUpdate] = 0;
			profile[LoadAction::GroupChat] = 0;
			return profile;
		}
	}

	HubRun::HubRun(asio::io_service& io, std::vector<uint32> persistentMaps, const LoadOptions& options)
		: m_io(io)
		, m_options(options)
		, m_timer(io)
		, m_schedule(MakeProfile(options.profile), options.clients, 1)
		, m_maps(std::move(persistentMaps))
		, m_workers(options.playedWorkers)
		, m_players(options.clients)
	{
		m_maps.resize(std::min<size_t>(m_maps.size(), options.maps));
		for (uint32 map = FirstMadeUpMap; m_maps.size() < options.maps; ++map)
		{
			m_maps.push_back(map);
		}

		m_report.clients = options.clients;
		m_report.maxScheduleDelay = MaxLateness;
		for (uint32 i = 0; i < options.playedWorkers; ++i)
		{
			AddWorker(i);
		}
		for (uint32 i = 0; i < options.nodes; ++i)
		{
			AddNode(options.clients * 2 / options.nodes + 100);
		}
	}

	void HubRun::AddWorker(const uint32 index)
	{
		PlayedWorker& played = m_workers[index];
		played.bus = std::make_unique<MessageBus>([&io = m_io](std::function<void()> work) { asio::post(io, std::move(work)); }, &GetAsyncTimeMs, false);
		played.connector = std::make_unique<HubConnector>(m_io, *played.bus, &GetAsyncTimeMs);
		played.connector->ready.connect([this, index](WorkerId) { OnWorkerReady(index); });
		played.connector->adopted.connect([this, index](WorkerId)
		{
			ILOG("Worker " << index + 1 << " reports to a new hub");
			m_workers[index].worker->Report();
		});
		played.connector->hubReplaced.connect([this]() { Fail("the hub has forgotten a worker"); });
	}

	void HubRun::AddNode(const uint32 capacity)
	{
		auto node = std::make_unique<HubNode>(m_io, &GetAsyncTimeMs, m_maps, capacity);
		node->ready.connect([this, played = node.get()](const uint64 number) { m_nodesByNumber[number] = played; });
		node->lost.connect([this]() { Fail("the hub has forgotten a node"); });
		m_nodes.push_back(std::move(node));
	}

	void HubRun::OnWorkerReady(const uint32 index)
	{
		PlayedWorker& played = m_workers[index];
		played.worker = std::make_unique<HubWorker>(*played.bus, m_report, m_options.firstCharacter, index);
		played.worker->entered.connect([this](const uint32 client) { OnEntered(client); });
		played.worker->mapChanged.connect([this](const uint32 client) { OnMapChanged(client); });
		played.worker->failed.connect([this](const uint32 client, const String& reason) { OnFailed(client, reason); });
		played.worker->instanceChanged.connect([this](const NodeId fromNode, const InstanceId& from, const NodeId toNode, const InstanceId& to)
		{
			if (const auto it = m_nodesByNumber.find(toNode); it != m_nodesByNumber.end())
			{
				it->second->Enter(to);
			}
			if (const auto it = m_nodesByNumber.find(fromNode); it != m_nodesByNumber.end())
			{
				it->second->Leave(from);
			}
		});
	}

	void HubRun::Start()
	{
		Enter(Phase::Connecting, GetAsyncTimeMs());
		for (uint32 i = 0; i < m_nodes.size(); ++i)
		{
			const String name = load_identity::GetNodeName(i);
			m_nodes[i]->Login(m_options.world.host, m_options.world.port, name, load_identity::GetPasswordHash(name, load_identity::NodePassword));
		}
		for (uint32 i = 0; i < m_workers.size(); ++i)
		{
			// Nobody connects to a played worker, so the port only has to look like one.
			const String name = load_identity::GetWorkerName(i);
			m_workers[i].connector->Login(m_options.world.host, m_options.world.port, name, load_identity::GetPasswordHash(name, load_identity::WorkerPassword), "127.0.0.1", 1);
		}
		ScheduleTick();
	}

	void HubRun::Enter(const Phase phase, const GameTime now)
	{
		m_phase = phase;
		m_phaseStart = now;
	}

	void HubRun::ScheduleTick()
	{
		m_timer.expires_after(TickInterval);
		m_timer.async_wait([this](const asio::error_code& error)
		{
			if (!error && m_phase != Phase::Done)
			{
				Tick();
				ScheduleTick();
			}
		});
	}

	void HubRun::Tick()
	{
		const GameTime now = GetAsyncTimeMs();
		for (const PlayedWorker& played : m_workers)
		{
			if (!played.isLost)
			{
				played.connector->Update();
			}
		}
		for (const auto& node : m_nodes)
		{
			node->Update();
		}
		if (now - m_lastSecond >= constants::OneSecond)
		{
			m_lastSecond = now;
			for (const PlayedWorker& played : m_workers)
			{
				if (played.isLost)
				{
					continue;
				}
				played.bus->Update();
				if (played.worker)
				{
					played.worker->ReportLoad();
				}
			}
		}

		switch (m_phase)
		{
		case Phase::Connecting:
			if (m_nodesByNumber.size() == m_nodes.size() &&
				std::ranges::all_of(m_workers, [](const PlayedWorker& played) { return played.worker && played.bus->AreServicesReachable(); }))
			{
				ILOG(m_workers.size() << " workers and " << m_nodes.size() << " nodes are connected");
				Enter(Phase::LoggingIn, now);
			}
			else if (now - m_phaseStart > ConnectLimit)
			{
				Fail("the hub did not let everybody in in time");
			}
			break;

		case Phase::LoggingIn: TickLogin(now); break;

		case Phase::Settling:
			LoginAgain(now);
			if (now - m_phaseStart >= SettleTime)
			{
				// From here on everything counts anew.
				m_report.loginRequests = std::exchange(m_report.requests, {});
				m_report.enterWorld = {};
				m_report.fewestInWorld = CountInWorld(now);
				for (uint32 client = 0; client < m_players.size(); ++client)
				{
					if (m_players[client].isInWorld)
					{
						m_schedule.Start(client, now);
					}
				}
				std::cout << "MEASURING" << std::endl;
				Enter(Phase::Measuring, now);
			}
			break;

		case Phase::Measuring: TickMeasurement(now); break;
		case Phase::Finishing: TickFinish(now); break;
		case Phase::Done: break;
		}
	}

	void HubRun::Login(const uint32 client, const GameTime now)
	{
		Player& player = m_players[client];
		player.loginAt = 0;
		player.travelsSince = now;
		GetWorkerOf(client).Login(client, m_maps[m_options.GetFirstMapOf(client)]);
	}

	void HubRun::LoginAgain(const GameTime now)
	{
		for (uint32 client = 0; client < m_players.size(); ++client)
		{
			if (m_players[client].loginAt != 0 && m_players[client].loginAt <= now)
			{
				Login(client, now);
			}
		}
	}

	void HubRun::TickLogin(const GameTime now)
	{
		const uint64 due = (now - m_phaseStart) * m_options.loginsPerSecond / constants::OneSecond + 1;
		while (m_loginsStarted < m_players.size() && m_loginsStarted < due)
		{
			Login(m_loginsStarted++, now);
		}
		LoginAgain(now);

		const uint32 inWorld = CountInWorld(now);
		if (inWorld == m_players.size())
		{
			m_report.loginsPerSecond = inWorld * 1000.0 / static_cast<double>(std::max<GameTime>(now - m_phaseStart, 1));

			const uint32 size = m_options.profile.groupSize;
			const uint32 grouped = inWorld * m_options.profile.groupedPercent / 100 / size * size;
			for (uint32 client = 0; client < grouped; ++client)
			{
				m_report.withoutGroup += GetWorkerOf(client).GetGroup(client) == 0 ? 1 : 0;
			}
			ILOG(inWorld << " players are in the world, " << m_report.loginsPerSecond << " logins per second");
			Enter(Phase::Settling, now);
			return;
		}

		const GameTime limit = m_players.size() * constants::OneSecond / m_options.loginsPerSecond + 4 * TravelLimit;
		if (now - m_phaseStart > limit)
		{
			m_report.fewestInWorld = inWorld;
			++m_report.failures["not everybody got into the world in time"];
			Enter(Phase::Finishing, now);
		}
	}

	void HubRun::TickMeasurement(const GameTime now)
	{
		if (now - m_phaseStart >= m_options.seconds * constants::OneSecond)
		{
			std::cout << "MEASURED" << std::endl;
			m_report.duration = now - m_phaseStart;
			Enter(Phase::Finishing, now);
			return;
		}

		if (m_options.loseWorkerAfter != 0 && !m_workers.back().isLost && now - m_phaseStart >= m_options.loseWorkerAfter * constants::OneSecond)
		{
			LoseWorker();
		}

		LoginAgain(now);
		for (const LoadSchedule::Due& due : m_schedule.TakeDue(now))
		{
			// Every action is timed on its own, the ones before it take time as well.
			const GameTime started = GetAsyncTimeMs();
			if (Carry(due.client, due.action, started))
			{
				++m_report.actions[static_cast<size_t>(due.action)];
				m_report.scheduleDelay.Add(started - due.time);
			}
			else
			{
				++m_report.skippedActions;
			}
		}

		if (now - m_lastSample >= 100)
		{
			m_lastSample = now;
			m_report.fewestInWorld = std::min(m_report.fewestInWorld, CountInWorld(now));
		}
	}

	void HubRun::LoseWorker()
	{
		const uint32 count = static_cast<uint32>(m_workers.size());
		m_workers.back().connector->Stop();
		m_workers.back().isLost = true;
		for (uint32 client = count - 1; client < m_players.size(); client += count)
		{
			m_schedule.Stop(client);
			m_players[client].isGone = true;
			m_players[client].loginAt = 0;
		}
		ILOG("Worker " << count << " is gone with its players");
	}

	bool HubRun::Carry(const uint32 client, const LoadAction action, const GameTime now)
	{
		Player& player = m_players[client];
		HubWorker& worker = GetWorkerOf(client);
		if (!worker.IsInWorld(client))
		{
			return false;
		}

		switch (action)
		{
		case LoadAction::Whisper:
		{
			const uint32 count = static_cast<uint32>(m_players.size());
			worker.Whisper(client, load_identity::GetCharacterName((client + count / 2) % count));
			return true;
		}

		case LoadAction::ChannelChat:
			return worker.WriteToChannel(client);

		case LoadAction::MapChange:
		{
			const auto map = std::ranges::find(m_maps, worker.GetMap(client));
			player.travelsSince = now;
			worker.ChangeMap(client, map == m_maps.end() || map + 1 == m_maps.end() ? m_maps.front() : *(map + 1));
			return true;
		}

		case LoadAction::Relog:
			m_schedule.Stop(client);
			worker.Logout(client);
			player.isInWorld = false;
			player.isExpected = true;
			player.travelsSince = now;
			player.loginAt = now + ReloginDelay;
			return true;

		default:
			return false;
		}
	}

	void HubRun::OnEntered(const uint32 client)
	{
		const GameTime now = GetAsyncTimeMs();
		Player& player = m_players[client];
		player.isInWorld = true;
		player.isExpected = false;
		m_report.enterWorld.Add(now - player.travelsSince);
		if (m_phase == Phase::Measuring)
		{
			m_schedule.Start(client, now);
		}
	}

	void HubRun::OnMapChanged(const uint32 client)
	{
		m_report.mapChange.Add(GetAsyncTimeMs() - m_players[client].travelsSince);
	}

	void HubRun::OnFailed(const uint32 client, const String& reason)
	{
		if (m_phase == Phase::Done || m_players[client].isGone)
		{
			return;
		}

		++m_report.failures["session: " + reason];
		Player& player = m_players[client];
		if (m_phase == Phase::Measuring && !std::exchange(player.wasLost, true))
		{
			++m_report.lostClients;
		}
		player.isInWorld = false;
		player.isExpected = false;
		player.loginAt = GetAsyncTimeMs() + ReloginDelay;
		m_schedule.Stop(client);
	}

	void HubRun::TickFinish(const GameTime now)
	{
		if (now - m_phaseStart <= (GetOpenRequests() == 0 ? MinFinishTime : LoadReport::AnswerLimit))
		{
			return;
		}

		m_report.unansweredRequests += GetOpenRequests();
		m_exitCode = Publish(m_report, m_options.reportFile) ? 0 : 2;
		Finish();
	}

	uint32 HubRun::CountInWorld(const GameTime now) const
	{
		return static_cast<uint32>(std::ranges::count_if(m_players, [now](const Player& player)
		{
			return player.isInWorld || player.isGone || (player.isExpected && now < player.travelsSince + TravelLimit);
		}));
	}

	size_t HubRun::GetOpenRequests() const
	{
		size_t count = 0;
		for (const PlayedWorker& played : m_workers)
		{
			count += played.worker && !played.isLost ? played.worker->GetOpenRequests() : 0;
		}
		return count;
	}

	void HubRun::Fail(const String& reason)
	{
		if (m_phase != Phase::Done)
		{
			ELOG("The run failed: " << reason);
			m_exitCode = 1;
			Finish();
		}
	}

	void HubRun::Finish()
	{
		m_phase = Phase::Done;
		m_io.stop();
	}
}

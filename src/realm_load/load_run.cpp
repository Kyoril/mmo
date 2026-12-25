// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_run.h"
#include "load_identity.h"

#include "base/clock.h"
#include "base/constants.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>

namespace mmo
{
	namespace
	{
		constexpr auto TickInterval = std::chrono::milliseconds(10);

		/// How long a client may be on its way before it counts as lost.
		constexpr GameTime TravelLimit = 15 * constants::OneSecond;

		/// How long a client stays away on a relog, and after its connection was lost.
		constexpr GameTime ReconnectDelay = constants::OneSecond;

		constexpr GameTime NodeTimeout = 60 * constants::OneSecond;

		/// run.ps1 reads the processor time of the tool after the measurement, so the tool has to live on for a moment.
		constexpr GameTime MinFinishTime = 2 * constants::OneSecond;

		SHA1Hash GetNodePasswordHash(const String& name)
		{
			const String text = name + ":" + load_identity::NodePassword;
			return sha1(text.data(), text.size());
		}
	}

	LoadRun::LoadRun(asio::io_service& ioService, TimerQueue& timerQueue, const proto::Project& project, const LoadOptions& options)
		: m_ioService(ioService)
		, m_options(options)
		, m_timer(ioService)
		, m_schedule(options.profile, options.clients, 1)
	{
		std::vector<uint32> maps;
		for (const auto& map : project.maps.getTemplates().entry())
		{
			maps.push_back(map.id());
			if (map.instancetype() == proto::MapEntry_MapInstanceType_GLOBAL && m_changeMaps.size() < 2)
			{
				m_changeMaps.push_back(map.id());
			}
		}

		if (options.mode != LoadOptions::Mode::Prepare)
		{
			const uint32 nodes = options.mode == LoadOptions::Mode::CheckNode ? 1 : options.nodes;
			for (uint32 i = 0; i < nodes; ++i)
			{
				const String name = load_identity::GetNodeName(i);
				auto node = std::make_shared<LoadNode>(ioService, timerQueue, project, name, GetNodePasswordHash(name), maps, options.clients * 2 / nodes + 100);
				node->ready.connect([this]() { OnNodeReady(); });
				node->failed.connect([this](const String& reason) { Fail("node: " + reason); });
				node->saveConfirmed.connect([this](const GameTime duration)
					{
						m_report.save.Add(duration);
						if (duration > LoadReport::AnswerLimit)
						{
							++m_report.lostSaves;
						}
					});
				node->saveFailed.connect([this]() { ++m_report.failedSaves; });
				m_nodes.push_back(std::move(node));
			}
		}

		if (options.mode != LoadOptions::Mode::CheckNode)
		{
			BigNumber sessionKey;
			sessionKey.setHexStr(load_identity::SessionKeyHex);
			const uint32 clients = options.mode == LoadOptions::Mode::Prepare ? 1 : options.clients;
			m_players.resize(clients);
			for (uint32 i = 0; i < clients; ++i)
			{
				auto client = std::make_unique<LoadClient>(ioService, i, sessionKey);
				client->enteredWorld.connect([this, i]() { OnEnteredWorld(i); });
				client->closed.connect([this, i](const String& reason) { OnClientClosed(i, reason); });
				client->whisperReceived.connect([this](const uint64 stamp) { OnWhisper(stamp); });
				m_players[i].client = std::move(client);
			}
		}
		m_report.clients = options.clients;
	}

	void LoadRun::Start()
	{
		const GameTime now = GetAsyncTimeMs();
		Enter(Phase::ConnectingNodes, now);
		for (const auto& node : m_nodes)
		{
			node->Connect(m_options.world.host, m_options.world.port);
		}

		if (m_options.mode == LoadOptions::Mode::Prepare)
		{
			LoadClient& client = *m_players.front().client;
			client.SetCreatesCharacter();
			client.characterCreated.connect([this]()
				{
					ILOG("The character " << load_identity::GetCharacterName(0) << " exists");
					m_exitCode = 0;
					Finish();
				});
			client.Connect(m_options.GetRealmOf(0).host, m_options.GetRealmOf(0).port);
		}
		ScheduleTick();
	}

	void LoadRun::OnNodeReady()
	{
		if (++m_nodesReady < m_nodes.size())
		{
			return;
		}

		ILOG(m_nodesReady << " nodes are connected");
		if (m_options.mode == LoadOptions::Mode::CheckNode)
		{
			// The realm closes the link if it does not like what the node announced.
			m_exitCode = 0;
		}
	}

	void LoadRun::Enter(const Phase phase, const GameTime now)
	{
		m_phase = phase;
		m_phaseStart = now;
	}

	void LoadRun::ScheduleTick()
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

	void LoadRun::Tick()
	{
		for (const auto& node : m_nodes)
		{
			node->Update();
		}

		const GameTime now = GetAsyncTimeMs();
		switch (m_phase)
		{
		case Phase::ConnectingNodes:
			if (m_options.mode == LoadOptions::Mode::CheckNode)
			{
				// Long enough for run.ps1 to see the node in the realm's list.
				if (m_nodesReady > 0 && now - m_phaseStart > m_options.seconds * constants::OneSecond)
				{
					Finish();
				}
			}
			else if (m_options.mode == LoadOptions::Mode::Measure && m_nodesReady == m_nodes.size())
			{
				Enter(Phase::LoggingIn, now);
				break;
			}
			if (m_exitCode != 0 && now - m_phaseStart > NodeTimeout)
			{
				Fail("the realm did not answer in time");
			}
			break;

		case Phase::LoggingIn: TickLogin(now); break;
		case Phase::FormingGroups: TickGroups(now); break;
		case Phase::Measuring: TickMeasurement(now); break;
		case Phase::Finishing: TickFinish(now); break;
		case Phase::Done: break;
		}
	}

	void LoadRun::Connect(const uint32 index, const GameTime now)
	{
		Player& player = m_players[index];
		player.reconnectAt = 0;
		player.travelsSince = now;
		const ServerAddress& realm = m_options.GetRealmOf(index);
		player.client->Connect(realm.host, realm.port);
	}

	void LoadRun::Reconnect(const GameTime now)
	{
		for (uint32 i = 0; i < m_players.size(); ++i)
		{
			if (m_players[i].reconnectAt != 0 && m_players[i].reconnectAt <= now)
			{
				Connect(i, now);
			}
		}
	}

	void LoadRun::TickLogin(const GameTime now)
	{
		const uint64 due = (now - m_phaseStart) * m_options.loginsPerSecond / constants::OneSecond + 1;
		while (m_loginsStarted < m_players.size() && m_loginsStarted < due)
		{
			Connect(m_loginsStarted++, now);
		}
		Reconnect(now);

		const uint32 inWorld = CountInWorld(now);
		if (inWorld == m_players.size())
		{
			m_report.loginsPerSecond = inWorld * 1000.0 / static_cast<double>(std::max<GameTime>(now - m_phaseStart, 1));
			ILOG(inWorld << " clients are in the world, " << m_report.loginsPerSecond << " logins per second");
			Enter(Phase::FormingGroups, now);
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

	void LoadRun::TickGroups(const GameTime now)
	{
		Reconnect(now);

		// The leader invites one member per second.
		const uint32 size = m_options.profile.groupSize;
		const uint32 grouped = static_cast<uint32>(m_players.size()) * m_options.profile.groupedPercent / 100 / size * size;
		const GameTime elapsed = now - m_phaseStart;
		if (grouped > 0 && m_inviteRound + 1 < size && elapsed >= m_inviteRound * constants::OneSecond)
		{
			++m_inviteRound;
			for (uint32 leader = 0; leader < grouped; leader += size)
			{
				m_players[leader].client->InviteToGroup(load_identity::GetCharacterName(leader + m_inviteRound));
			}
			return;
		}

		const uint32 count = GetGroupedClients();

		// Always the same time, also if everybody has a group long before: the realm is still writing the groups to the
		// database then, and how long the first saves wait for that is not what is to be measured.
		if (grouped > 0 && elapsed <= (size + 10) * constants::OneSecond)
		{
			return;
		}

		m_grouped = grouped;
		m_report.withoutGroup = grouped - std::min(count, grouped);
		ILOG(count << " clients are in groups, measuring for " << m_options.seconds << " seconds");

		m_report.fewestInWorld = CountInWorld(now);
		m_report.enterWorld = {};
		for (uint32 i = 0; i < m_players.size(); ++i)
		{
			if (m_players[i].client->GetState() == LoadClient::State::InWorld)
			{
				m_schedule.Start(i, now);
			}
		}
		std::cout << "MEASURING" << std::endl;
		Enter(Phase::Measuring, now);
	}

	void LoadRun::TickMeasurement(const GameTime now)
	{
		if (now - m_phaseStart >= m_options.seconds * constants::OneSecond)
		{
			std::cout << "MEASURED" << std::endl;
			m_report.duration = now - m_phaseStart;
			Enter(Phase::Finishing, now);
			return;
		}

		Reconnect(now);
		for (const LoadSchedule::Due& due : m_schedule.TakeDue(now))
		{
			// Every action is timed on its own, the ones before it take time as well.
			const GameTime started = GetAsyncTimeMs();
			if (Carry(due.client, due.action, started))
			{
				++m_report.actions[static_cast<size_t>(due.action)];
				m_report.scheduleDelay.Add(started - due.time);
			}
			else if (due.client < m_grouped || (due.action != LoadAction::GroupUpdate && due.action != LoadAction::GroupChat))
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

	void LoadRun::TickFinish(const GameTime now)
	{
		const bool isAnswered = m_whispers.empty() && GetPendingSaves() == 0;
		if (now - m_phaseStart <= (isAnswered ? MinFinishTime : LoadReport::AnswerLimit))
		{
			return;
		}

		m_report.lostWhispers += m_whispers.size();
		m_report.lostSaves += GetPendingSaves();
		for (const auto& node : m_nodes)
		{
			m_report.unwrittenSaves += node->GetUnwrittenSaves();
		}

		uint64 packets = 0;
		for (const Player& player : m_players)
		{
			packets += player.client->GetPacketsReceived();
		}
		for (const auto& node : m_nodes)
		{
			for (const auto& [opCode, count] : node->GetIgnoredOrders())
			{
				WLOG("The realm sent order " << static_cast<uint32>(opCode) << " " << count << " times, which the tool does not carry out");
			}
		}

		String reason;
		const bool isValid = IsValid(m_report, reason);
		const String json = ToJson(m_report);
		std::cout << json << std::flush;
		ILOG("The clients received " << packets << " packets");
		if (!m_options.reportFile.empty())
		{
			std::ofstream file(m_options.reportFile, std::ios::trunc);
			file << json;
			if (!file)
			{
				ELOG("Could not write the report to " << m_options.reportFile);
			}
		}
		if (!isValid)
		{
			ELOG("The run does not count: " << reason);
		}
		m_exitCode = isValid ? 0 : 2;
		Finish();
	}

	bool LoadRun::Carry(const uint32 index, const LoadAction action, const GameTime now)
	{
		Player& player = m_players[index];
		LoadClient& client = *player.client;
		const uint64 guid = client.GetCharacterGuid();
		LoadNode* const node = GetNodeOf(guid);
		if (client.GetState() != LoadClient::State::InWorld || !node)
		{
			return false;
		}

		switch (action)
		{
		case LoadAction::Save:
			node->Save(guid);
			return true;

		case LoadAction::GroupUpdate:
			if (!node->IsGrouped(guid))
			{
				return false;
			}
			node->SendGroupUpdate(guid);
			return true;

		case LoadAction::Whisper:
		{
			const uint32 count = static_cast<uint32>(m_players.size());
			const uint32 target = (index + count / 2) % count;
			if (target == index || m_players[target].client->GetState() != LoadClient::State::InWorld)
			{
				return false;
			}
			const uint64 stamp = m_nextStamp++;
			m_whispers[stamp] = { now, target };
			client.Whisper(load_identity::GetCharacterName(target), stamp);
			return true;
		}

		case LoadAction::GroupChat:
			if (!node->IsGrouped(guid))
			{
				return false;
			}
			client.SendGroupChat();
			return true;

		case LoadAction::ChannelChat:
			if (!client.HasChannel())
			{
				return false;
			}
			client.SendChannelChat();
			return true;

		case LoadAction::MapChange:
			if (m_changeMaps.size() < 2)
			{
				return false;
			}
			player.travelsSince = now;
			player.isExpected = true;
			node->RequestMapChange(guid, node->GetMapOf(guid) == m_changeMaps[0] ? m_changeMaps[1] : m_changeMaps[0]);
			return true;

		case LoadAction::Relog:
			m_schedule.Stop(index);
			std::erase_if(m_whispers, [index](const auto& entry) { return entry.second.target == index; });
			player.isExpected = true;
			player.isRelog = true;
			player.travelsSince = now;
			player.reconnectAt = now + ReconnectDelay;
			client.Leave();
			return true;

		default:
			return false;
		}
	}

	void LoadRun::OnEnteredWorld(const uint32 index)
	{
		const GameTime now = GetAsyncTimeMs();
		Player& player = m_players[index];
		const GameTime since = std::exchange(player.travelsSince, 0);
		const bool isMapChange = std::exchange(player.isExpected, false) && !std::exchange(player.isRelog, false);
		if (since != 0)
		{
			(isMapChange ? m_report.mapChange : m_report.enterWorld).Add(now - since);
		}

		if (m_phase == Phase::Measuring && !isMapChange)
		{
			m_schedule.Start(index, now);
		}
	}

	void LoadRun::OnClientClosed(const uint32 index, const String& reason)
	{
		if (m_options.mode == LoadOptions::Mode::Prepare)
		{
			Fail(reason);
			return;
		}
		if (m_phase == Phase::Done)
		{
			return;
		}

		++m_report.failures["client: " + reason];
		Player& player = m_players[index];
		if (m_phase == Phase::Measuring && !std::exchange(player.wasLost, true))
		{
			++m_report.lostClients;
		}
		player.isExpected = false;
		player.isRelog = false;
		player.travelsSince = 0;
		player.reconnectAt = GetAsyncTimeMs() + ReconnectDelay;
		m_schedule.Stop(index);
	}

	void LoadRun::OnWhisper(const uint64 stamp)
	{
		const auto it = m_whispers.find(stamp);
		if (it == m_whispers.end())
		{
			return;
		}

		const GameTime duration = GetAsyncTimeMs() - it->second.sent;
		m_report.whisper.Add(duration);
		if (duration > LoadReport::AnswerLimit)
		{
			++m_report.lostWhispers;
		}
		m_whispers.erase(it);
	}

	uint32 LoadRun::CountInWorld(const GameTime now) const
	{
		return static_cast<uint32>(std::count_if(m_players.begin(), m_players.end(), [now](const Player& player)
			{
				return player.client->GetState() == LoadClient::State::InWorld ||
					(player.isExpected && now < player.travelsSince + TravelLimit);
			}));
	}

	LoadNode* LoadRun::GetNodeOf(const uint64 guid) const
	{
		for (const auto& node : m_nodes)
		{
			if (node->HasCharacter(guid))
			{
				return node.get();
			}
		}
		return nullptr;
	}

	size_t LoadRun::GetPendingSaves() const
	{
		size_t count = 0;
		for (const auto& node : m_nodes)
		{
			count += node->GetPendingSaves();
		}
		return count;
	}

	uint32 LoadRun::GetGroupedClients() const
	{
		return static_cast<uint32>(std::count_if(m_players.begin(), m_players.end(), [this](const Player& player)
			{
				const LoadNode* node = GetNodeOf(player.client->GetCharacterGuid());
				return node && node->IsGrouped(player.client->GetCharacterGuid());
			}));
	}

	void LoadRun::Fail(const String& reason)
	{
		if (m_phase == Phase::Done)
		{
			return;
		}

		ELOG("The run failed: " << reason);
		m_exitCode = 1;
		Finish();
	}

	void LoadRun::Finish()
	{
		m_phase = Phase::Done;
		m_ioService.stop();
	}
}

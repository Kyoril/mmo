// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "load_client.h"
#include "load_node.h"
#include "load_options.h"
#include "load_statistics.h"

#include "asio/steady_timer.hpp"

#include <memory>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Plays nodes and clients from the first login to the report.
	class LoadRun final
	{
	public:
		explicit LoadRun(asio::io_service& ioService, TimerQueue& timerQueue, const proto::Project& project, const LoadOptions& options);

	public:
		/// Begins. The run stops the io service when it is over.
		void Start();

		/// Gets the exit code of the program: 0 if the run did what it was asked to.
		[[nodiscard]] int GetExitCode() const { return m_exitCode; }

	private:
		enum class Phase : uint8
		{
			ConnectingNodes,
			LoggingIn,
			FormingGroups,
			Measuring,
			/// Nothing new is started, answers still count.
			Finishing,
			Done
		};

		/// What the run knows about a client.
		struct Player
		{
			std::unique_ptr<LoadClient> client;

			/// When the client connected or was sent to another map, 0 if it is in the world.
			GameTime travelsSince = 0;

			/// The client is not in the world because the run wants it so.
			bool isExpected = false;
			bool isRelog = false;

			/// The connection was lost during the measurement.
			bool wasLost = false;

			/// When to connect again, 0 for never.
			GameTime reconnectAt = 0;
		};

		struct Whisper
		{
			GameTime sent = 0;
			uint32 target = 0;
		};

	private:
		void OnNodeReady();
		void OnEnteredWorld(uint32 index);
		void OnClientClosed(uint32 index, const String& reason);
		void OnWhisper(uint64 stamp);

		void ScheduleTick();
		void Tick();
		void TickLogin(GameTime now);
		void TickGroups(GameTime now);
		void TickMeasurement(GameTime now);
		void TickFinish(GameTime now);
		void Enter(Phase phase, GameTime now);

		void Connect(uint32 index, GameTime now);
		void Reconnect(GameTime now);

		/// Carries out an action.
		/// @returns False if the client cannot do it at the moment.
		bool Carry(uint32 index, LoadAction action, GameTime now);

		/// Counts the clients in the world, those that travel on purpose included.
		[[nodiscard]] uint32 CountInWorld(GameTime now) const;

		[[nodiscard]] LoadNode* GetNodeOf(uint64 guid) const;
		[[nodiscard]] size_t GetPendingSaves() const;
		[[nodiscard]] uint32 GetGroupedClients() const;

		void Fail(const String& reason);
		void Finish();

	private:
		asio::io_service& m_ioService;
		const LoadOptions& m_options;
		asio::steady_timer m_timer;
		LoadReport m_report;
		LoadSchedule m_schedule;
		std::vector<std::shared_ptr<LoadNode>> m_nodes;
		std::vector<Player> m_players;
		std::unordered_map<uint64, Whisper> m_whispers;

		/// Two persistent maps between which the clients change.
		std::vector<uint32> m_changeMaps;

		Phase m_phase { Phase::ConnectingNodes };
		GameTime m_phaseStart { 0 };
		GameTime m_lastSample { 0 };
		uint32 m_nodesReady { 0 };
		uint32 m_loginsStarted { 0 };
		uint32 m_inviteRound { 0 };

		/// The first clients are in groups, up to this one.
		uint32 m_grouped { 0 };
		uint64 m_nextStamp { 1 };
		int m_exitCode { 1 };
	};
}

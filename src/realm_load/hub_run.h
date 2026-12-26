// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "hub_node.h"
#include "hub_worker.h"
#include "load_options.h"
#include "load_statistics.h"

#include "messaging/hub_connector.h"

#include "asio/steady_timer.hpp"

#include <memory>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// Plays all workers and nodes of a realm against its hub, from the first login to the report. No client is connected
	/// to anything, so far more players can be played than with LoadRun.
	class HubRun final : public NonCopyable
	{
	public:
		/// @param persistentMaps Maps of the game data. If more are asked for, maps the game does not have are added: the hub does not mind.
		explicit HubRun(asio::io_service& io, std::vector<uint32> persistentMaps, const LoadOptions& options);

	public:
		/// Begins. The run stops the io service when it is over.
		void Start();

		/// Gets the exit code of the program: 0 if the run did what it was asked to.
		[[nodiscard]] int GetExitCode() const { return m_exitCode; }

	private:
		enum class Phase : uint8
		{
			Connecting,
			LoggingIn,
			/// The hub still works off what the logins have left behind.
			Settling,
			Measuring,
			/// Nothing new is started, answers still count.
			Finishing,
			Done
		};

		/// One worker of the realm, as a process of its own would have it.
		struct PlayedWorker
		{
			std::unique_ptr<MessageBus> bus;
			std::unique_ptr<HubConnector> connector;

			/// Exists as soon as the hub has given the worker a number.
			std::unique_ptr<HubWorker> worker;

			/// Whether the run let it disappear.
			bool isLost = false;
		};

		struct Player
		{
			bool isInWorld = false;

			/// Away because the run wants it so.
			bool isExpected = false;
			bool wasLost = false;

			/// Whether the run let its worker disappear. It counts as if it were in the world, because this is no fault of the hub.
			bool isGone = false;

			/// When the login or the change of the map began.
			GameTime travelsSince = 0;

			/// When to log in again, 0 for never.
			GameTime loginAt = 0;
		};

	private:
		void AddWorker(uint32 index);
		void AddNode(uint32 capacity);
		void OnWorkerReady(uint32 index);

		void ScheduleTick();
		void Tick();
		void TickLogin(GameTime now);
		void TickMeasurement(GameTime now);
		void TickFinish(GameTime now);

		/// The last worker is gone from one moment to the next, and its players with it.
		void LoseWorker();
		void Enter(Phase phase, GameTime now);

		void Login(uint32 client, GameTime now);
		void LoginAgain(GameTime now);

		/// Carries out an action.
		/// @returns false if the client cannot do it at the moment.
		bool Carry(uint32 client, LoadAction action, GameTime now);

		void OnEntered(uint32 client);
		void OnMapChanged(uint32 client);
		void OnFailed(uint32 client, const String& reason);

		/// Members of a group are on different workers, as with clients that connect one after the other.
		[[nodiscard]] HubWorker& GetWorkerOf(const uint32 client) const { return *m_workers[client % m_workers.size()].worker; }

		/// Counts the players in the world, those that are away on purpose included.
		[[nodiscard]] uint32 CountInWorld(GameTime now) const;
		[[nodiscard]] size_t GetOpenRequests() const;

		void Fail(const String& reason);
		void Finish();

	private:
		asio::io_service& m_io;
		const LoadOptions& m_options;
		asio::steady_timer m_timer;
		LoadReport m_report;
		LoadSchedule m_schedule;
		std::vector<uint32> m_maps;
		std::vector<PlayedWorker> m_workers;
		std::vector<std::unique_ptr<HubNode>> m_nodes;
		std::unordered_map<uint64, HubNode*> m_nodesByNumber;
		std::vector<Player> m_players;

		Phase m_phase = Phase::Connecting;
		GameTime m_phaseStart = 0;
		GameTime m_lastSample = 0;
		GameTime m_lastSecond = 0;
		uint32 m_loginsStarted = 0;
		int m_exitCode = 1;
	};
}

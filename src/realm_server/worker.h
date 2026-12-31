// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_context.h"
#include "realm_databases.h"
#include "repeating_timer.h"
#include "modules/realm_module.h"
#include "sessions/character_administration.h"
#include "sessions/character_writer.h"
#include "sessions/kept_saves_writer.h"
#include "sessions/follow_links.h"
#include "sessions/hub_wait.h"
#include "sessions/group_sessions.h"
#include "sessions/node_links.h"
#include "sessions/player_manager.h"
#include "sessions/realm_bag_handover.h"
#include "sessions/realm_state.h"
#include "sessions/world_manager.h"

#include "base/countdown.h"
#include "base/non_copyable.h"
#include "base/signal.h"
#include "game_protocol/game_server.h"

#include <memory>
#include <optional>

namespace mmo
{
	class PetModule;

	/// The part of the realm that holds the connections of the clients: their sessions, their characters and the links to the
	/// world nodes on which they play. Everything several players share it asks the services for.
	class Worker final : public NonCopyable
	{
	public:
		/// @param context The bus has to know the number of this worker.
		explicit Worker(const RealmContext& context, RealmDatabases& databases);

		~Worker() override;

	public:
		/// Fired once at the end of a shutdown, when everything is saved or took too long.
		signal<void()> finished;

	public:
		/// Accepts players from now on.
		[[nodiscard]] bool Open();

		/// Tells a hub that has taken this worker over everything it has to know. Its services open afterwards.
		void ReportToHub();

		/// Logs everybody out, and finishes when their characters are saved. The rest of the realm goes on.
		void StopWhenSaved();

		/// Closes everything at once.
		void Close();

	private:
		void AnswerWorkers();
		void ReportLoad();
		void LogOutAll();
		void OnClientConnected(std::shared_ptr<PlayerManager::Client> connection);

		/// Fires finished once a condition holds, or after a while. Only the first call counts.
		/// @param isDone Asked several times a second.
		void FinishOnce(std::function<bool()> isDone);
		void CheckFinished();

	private:
		RealmContext m_context;
		RealmDatabases& m_databases;
		RealmState m_realmState;
		PlayerManager m_playerManager;
		WorldManager m_worldManager;
		RealmBagHandover m_realmBagHandover;
		CharacterAdministration m_characterAdministration;
		CharacterWriter m_characterWriter;
		KeptSavesWriter m_keptSavesWriter;
		NodeLinks m_nodeLinks;
		GroupSessions m_groupSessions;
		FollowLinks m_followLinks;
		HubWait m_hubWait;
		RealmModules m_modules;

		/// One of the modules. World nodes report pets to it.
		PetModule* m_petModule = nullptr;
		std::unique_ptr<game::Server> m_playerServer;
		scoped_connection_container m_connections;
		Countdown m_connectionCheck;
		std::optional<RepeatingTimer> m_linkTimer;
		std::optional<RepeatingTimer> m_loadTimer;
		std::function<bool()> m_isDone;
		GameTime m_finishDeadline = 0;
	};
}

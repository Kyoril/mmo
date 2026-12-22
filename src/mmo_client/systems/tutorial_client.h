// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "client_data/project.h"
#include "game/tutorial_state.h"
#include "net/realm_connector.h"

#include <set>

struct lua_State;

namespace mmo
{
	class QuestClient;

	/// Keeps what the account has learned from the tutorial and gives the UI scripts everything they
	/// need to decide which hint to show. The lessons themselves are defined in the UI scripts
	/// (Interface/GameUI/Tutorial).
	///
	/// The realm sends the state once per login. It is kept here, so it survives a UI reload. Changes
	/// apply locally at once and are sent without waiting for an answer. Until the state is known
	/// (or for the whole session, if the realm never sends it) every change is refused.
	///
	/// Script event: TUTORIAL_STATE_CHANGED, when the state arrived, was reset or switched on or off.
	class TutorialClient final : public NonCopyable
	{
	public:
		explicit TutorialClient(RealmConnector& connector, const QuestClient& questClient, const proto_client::Project& project);

	public:
		/// Registers the packet handler.
		void Initialize();

		/// Unregisters the packet handler and forgets the state. Called when the character leaves the world.
		void Shutdown();

		/// Registers the script API.
		void RegisterScriptFunctions(lua_State* lua);

		/// Notes that the character was rewarded for a quest.
		void OnQuestRewarded(uint32 questId);

	private:
		PacketParseResult OnTutorialState(game::IncomingPacket& packet);

		/// Marks a lesson as completed. Does nothing if it already is.
		void CompleteLesson(int32 lessonId);

		/// Switches the hints on or off.
		void SetEnabled(bool enabled);

		/// Forgets every completed lesson and switches the hints on.
		void Reset();

		/// Whether the player stands in the area of the quest's objective.
		[[nodiscard]] bool IsInQuestArea(uint32 questId) const;

		/// The number of kills counted for the quest's first objective, 0 if the quest is not in the log.
		[[nodiscard]] uint32 GetQuestKillProgress(uint32 questId) const;

		/// Whether the player is on a map that every group gets a copy of.
		[[nodiscard]] bool IsInInstance() const;

	private:
		RealmConnector& m_connector;
		const QuestClient& m_questClient;
		const proto_client::Project& m_project;
		RealmConnector::PacketHandlerHandleContainer m_handlers;
		bool m_known = false;
		bool m_enabled = true;
		bool m_introQuestRewarded = false;
		std::set<uint16> m_completedLessons;
	};
}

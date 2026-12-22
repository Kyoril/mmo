// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "database.h"
#include "game/tutorial_state.h"

#include <functional>
#include <optional>

namespace mmo
{
	class PlayerManager;

	/// Tutorial progress of an account: whether hints are shown and which lessons it has completed.
	///
	/// The state is loaded and sent once per login; from then on the client keeps it and only reports
	/// changes, which are stored. Nothing is cached here. Lesson ids are opaque to the realm: the
	/// client's UI scripts define the lessons.
	///
	/// Every database request is keyed by the account, so its loads and changes run in the order they
	/// were made.
	///
	/// While the TUTORIAL subsystem is off, no state is sent (the client then shows no hints) and
	/// changes are ignored.
	class TutorialModule final : public RealmModule
	{
	public:
		/// Called with the loaded state, on the io thread.
		typedef std::function<void(const game::TutorialState&)> LoadedCallback;

	public:
		explicit TutorialModule(AsyncTutorialDatabase& database, PlayerManager& playerManager);

	public:
		[[nodiscard]] const char* GetName() const override { return "Tutorial"; }

		[[nodiscard]] std::optional<game::Subsystem> GetSubsystem() const override { return game::subsystem::Tutorial; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		/// Loads the state of the player's account and sends it to the client.
		void OnEnteredWorld(Player& player) override;

	public:
		/// Loads the state of an account.
		/// @param introQuestRewarded Passed through to the state: whether the character that entered the
		///        world was already rewarded for game::TutorialIntroQuestId.
		/// @param loaded Called with the state. Not called if it could not be loaded.
		void LoadState(uint64 accountId, bool introQuestRewarded, LoadedCallback loaded);

		/// Stores that an account has completed a lesson.
		/// @return False if the id is not a valid lesson id; nothing is stored then.
		bool CompleteLesson(uint64 accountId, uint32 lessonId);

		/// Switches the hints of an account on or off.
		void SetEnabled(uint64 accountId, bool enabled);

		/// Forgets every completed lesson of an account and switches its hints on.
		void Reset(uint64 accountId);

	private:
		PacketParseResult OnLessonCompleted(Player& player, game::IncomingPacket& packet);

		PacketParseResult OnSetEnabled(Player& player, game::IncomingPacket& packet);

		PacketParseResult OnReset(Player& player, game::IncomingPacket& packet);

	private:
		AsyncTutorialDatabase& m_database;
		PlayerManager& m_playerManager;
	};
}

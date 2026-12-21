// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shared/audio/audio.h"
#include "connection.h"
#include "game_states/game_state.h"

#include "screen.h"

#include "auth_protocol/auth_protocol.h"
#include "game_protocol/game_protocol.h"
#include "base/signal.h"
#include "frame_ui/frame_mgr.h"

#include <memory>
#include <optional>

namespace mmo
{
	class TimerQueue;
	class CharacterView;
	class LoginConnector;
	class RealmConnector;
	class Discord;
	class SoundEntryPlayer;
	class CharSelect;

	namespace proto_client
	{
		class Project;
	}

	/// Reason for returning to the login/character-select screen.
	enum class LoginReturnReason
	{
		/// Player explicitly chose to log out — no error shown.
		NormalLogout,
		/// The realm server connection dropped unexpectedly.
		RealmDisconnected,
		/// Entering the game world failed (e.g. world server down).
		EnterWorldFailed,
		/// The world is full; the character waits for a place.
		Queued,
	};

	/// This class represents the initial game state where the player is asked to enter
	/// his credentials in order to authenticate.
	class LoginState final
		: public GameState
	{
	public:
		explicit LoginState(GameStateMgr& gameStateManager, LoginConnector& loginConnector, RealmConnector& realmConnector, TimerQueue& timers, IAudio& audio, SoundEntryPlayer& soundEntryPlayer, Discord& discord, const proto_client::Project& project, CharSelect& charSelect);

		~LoginState() override;

	public:
		/// The default name of the login state
		static const std::string Name;

		/// Set this before transitioning to LoginState so OnEnter knows why we came back.
		static LoginReturnReason s_returnReason;

		/// Set alongside s_returnReason when the server told us why it dropped the session, so the
		/// login screen can show that instead of a generic connection error.
		static std::optional<auth::SessionKickReason> s_kickReason;

		/// Set alongside LoginReturnReason::Queued: the position in the login queue.
		static uint32 s_queuePosition;

	public:
		// Inherited via IGameState
		void OnEnter() override;

		void OnLeave() override;

		[[nodiscard]] std::string_view GetName() const override;
		
	private:
		/// Called when the screen layer should be painted. Should paint the scene.
		void OnPaint();

		/// 
		void OnAuthenticationResult(auth::AuthResult result);

		/// 
		void OnRealmListUpdated();


		void OnRealmAuthenticationResult(uint8 result);

		/// 
		void OnCharListUpdated();

		/// 
		PacketParseResult OnCharCreationResponse(game::IncomingPacket& packet);

		//
		void OnRealmDisconnected();

		/// Shows the position in the login queue, now or when the character list is there.
		void OnLoginQueueStatus(uint32 position);

		/// A place is held for the waiting character.
		void OnLoginQueueReady();

		/// Shows the login queue, or enters the world if there is a place by now. Needs the character list.
		void ProcessLoginQueue();

		/// Called when the login server terminated this session, telling the player why before the
		/// connection drops.
		void OnAccountKicked(auth::SessionKickReason reason);


		void QueueRealmListRequestTimer();


		void OnRealmListTimer();
		
		void ConsoleCommand_Login(const std::string& cmd, const std::string& arguments);

		/// Asks the character screen to enter the world with the selected character, now if the
		/// character list is showing, otherwise as soon as it arrives.
		void ConsoleCommand_EnterWorld(const std::string& cmd, const std::string& arguments);

		/// Hands a pending enter world request to the character screen once the list has arrived.
		void TryEnterWorld();

		/// Enter on the character screen enters the world, like clicking the button. Every key is also
		/// passed to the screens as GLUE_KEY_DOWN for their keyboard navigation.
		bool OnKeyDown(int32 key, bool repeat);

	private:
		LoginConnector& m_loginConnector;
		RealmConnector& m_realmConnector;
		ScreenLayerIt m_paintLayer;
		scoped_connection_container m_loginConnections;
		TimerQueue& m_timers;
		IAudio& m_audio;
		SoundEntryPlayer& m_soundEntryPlayer;
		Discord& m_discord;

		SoundIndex m_musicSound = InvalidSound;
		ChannelIndex m_musicChannel = InvalidChannel;

		/// Set by the enterworld command until the character screen has been asked to act on it.
		bool m_enterWorldRequested = false;

		/// Whether the character list has arrived since this state was entered.
		bool m_charListReceived = false;

		/// Position in the login queue, or 0 if no character waits.
		uint32 m_queuePosition = 0;

		/// Whether a place is held for the waiting character.
		bool m_queuePlaceReady = false;

		/// Set on a successful login: the next realm list may auto-connect to the last used realm.
		bool m_autoConnectToLastRealm = false;

		const proto_client::Project& m_project;

		/// The character selection, told about every character list that arrives.
		CharSelect& m_charSelect;
	};
}

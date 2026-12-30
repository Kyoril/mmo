// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "login_state.h"
#include "mmo_client/realm_choice.h"

#include "discord.h"
#include "game_state_mgr.h"
#include "event_loop.h"
#include "loading_screen.h"
#include "platform.h"
#include "world_state.h"
#include "console/console.h"
#include "console/console_var.h"
#include "login_account_memory.h"
#include "game_client/sound_entry_player.h"
#include "net/login_connector.h"
#include "net/realm_connector.h"
#include "char_creation/char_select.h"

#include "base/clock.h"
#include "base/timer_queue.h"
#include "frame_ui/frame_mgr.h"


namespace mmo
{
	extern ConsoleVar* s_lastRealmVar;

	namespace
	{
		/// How long the login music takes to fade out at most once the world is entered. A cold start loads
		/// for this long before anything of the world can be heard; the world ends the fade when it can.
		constexpr float MusicFadeOutSeconds = 12.0f;

		/// How long what is left of that fade may still be heard when the login music starts again.
		constexpr float MusicRestartFadeSeconds = 0.5f;

		/// Stores or forgets the account name of a login attempt, depending on the login screen's
		/// "remember account name" setting, and persists the change.
		/// @param accountName The account name the player just logged in with.
		void RememberAccountName(const std::string& accountName)
		{
			const ConsoleVar* rememberVar = ConsoleVarMgr::FindConsoleVar(RememberAccountNameCVar);
			ConsoleVar* nameVar = ConsoleVarMgr::FindConsoleVar(RememberedAccountNameCVar);
			if (rememberVar == nullptr || nameVar == nullptr)
			{
				return;
			}

			// Nothing writes the config on shutdown, so a remembered name only survives the
			// session if it is saved right here.
			if (ApplyRememberedAccountName(*rememberVar, *nameVar, accountName))
			{
				Console::ExecuteCommand("saveconfig");
			}
		}
	}

	uint32 g_mapId = 0;

	const std::string LoginState::Name = "login";
	LoginReturnReason LoginState::s_returnReason = LoginReturnReason::NormalLogout;
	std::optional<auth::SessionKickReason> LoginState::s_kickReason;
	
	/// This command will try to connect to the login server and make a login attempt using the
	/// first parameter as username and the other parameters as password.
	void LoginState::ConsoleCommand_Login(const std::string& cmd, const std::string& arguments)
	{
		const auto spacePos = arguments.find(' ');
		if (spacePos == std::string::npos)
		{
			ELOG("Invalid argument count!");
			return;
		}

		const std::string accountName = arguments.substr(0, spacePos);

		// Keep the account name for the next launch if the login screen asked for it. Only the
		// account name is ever written to the config, never the password.
		RememberAccountName(accountName);

		// Try to connect
		m_loginConnector.Connect(accountName, arguments.substr(spacePos + 1));

		FrameManager::Get().TriggerLuaEvent("LOGIN_CONNECT");
	}

	LoginState::LoginState(GameStateMgr& gameStateManager, LoginConnector& loginConnector,
		RealmConnector& realmConnector, TimerQueue& timers, IAudio& audio, SoundEntryPlayer& soundEntryPlayer, Discord& discord, const proto_client::Project& project, CharSelect& charSelect)
		: GameState(gameStateManager)
		, m_loginConnector(loginConnector)
		, m_realmConnector(realmConnector)
		, m_timers(timers)
		, m_audio(audio)
		, m_soundEntryPlayer(soundEntryPlayer)
		, m_discord(discord)
		, m_project(project)
		, m_charSelect(charSelect)
	{
	}

	LoginState::~LoginState() = default;

	void LoginState::OnEnter()
	{
		FrameManager& frameMgr = FrameManager::Get();
		
		// Make the top frame element
		const auto topFrame = frameMgr.CreateOrRetrieve("Frame", "TopFrame");
		topFrame->SetAnchor(anchor_point::Left, anchor_point::Left, nullptr);
		topFrame->SetAnchor(anchor_point::Top, anchor_point::Top, nullptr);
		topFrame->SetAnchor(anchor_point::Right, anchor_point::Right, nullptr);
		topFrame->SetAnchor(anchor_point::Bottom, anchor_point::Bottom, nullptr);
		frameMgr.SetTopFrame(topFrame);

		const GameTime enterTime = GetAsyncTimeMs();

		// The world state turns the listener with its camera; the glue screens listen straight ahead.
		m_audio.SetListenerOrientation(Vector3(0.0f, 0.0f, -1.0f), Vector3::UnitY);

		frameMgr.LoadUIFile("Interface/GlueUI/GlueUI.toc");

		// The screens show painted artwork: nothing to wait for, so they may fade in at once.
		frameMgr.TriggerLuaEvent("GLUE_SCENE_READY");
		ILOG("Glue UI: loaded after " << (GetAsyncTimeMs() - enterTime) << " ms");

		// Register drawing of the login ui
		m_paintLayer = Screen::AddLayer(std::bind(&LoginState::OnPaint, this), 1.0f, ScreenLayerFlags::IdentityTransform);

		// Register for signals of the login connector instance
		m_loginConnections += m_loginConnector.AuthenticationResult.connect(*this, &LoginState::OnAuthenticationResult);
		m_loginConnections += m_loginConnector.RealmListUpdated.connect(*this, &LoginState::OnRealmListUpdated);
		m_loginConnections += m_loginConnector.Kicked.connect(*this, &LoginState::OnAccountKicked);

		// Register for signals of the realm connector instance
		m_loginConnections += m_realmConnector.AuthenticationResult.connect(*this, &LoginState::OnRealmAuthenticationResult);
		m_loginConnections += m_realmConnector.CharListUpdated.connect(*this, &LoginState::OnCharListUpdated);

		m_loginConnections += m_realmConnector.Disconnected.connect(*this, &LoginState::OnRealmDisconnected);
		m_loginConnections += m_realmConnector.LoginQueueStatus.connect([this](uint32) { ProcessLoginQueue(); });
		m_loginConnections += m_realmConnector.LoginQueueReady.connect([this]() { ProcessLoginQueue(); });


		// Lets setup a test command
		Console::RegisterCommand("login", [&](const String& command, const String& args)
			{
				ConsoleCommand_Login(command, args);
			}, ConsoleCommandCategory::Debug, "Attempts to login with the given account name and password.");

		m_charListReceived = false;
		Console::RegisterCommand("enterworld", [&](const String& command, const String& args)
			{
				ConsoleCommand_EnterWorld(command, args);
			}, ConsoleCommandCategory::Debug, "Enters the world with the selected character as soon as the character list is shown.");

		m_loginConnections += EventLoop::KeyDown.connect(this, &LoginState::OnKeyDown);

		// The music starts in an update, once its file is loaded
		m_loginConnections += EventLoop::Idle.connect([this](const float deltaSeconds, const GameTime&)
			{
				m_audio.Update(Vector3::Zero, deltaSeconds);
			});

		if (m_realmConnector.IsConnected())
		{
			// Request a fresh character list from the server; the UI shows a loading dialog
			// while waiting. On EnterWorldFailed, an error will be shown once the list loads.
			m_realmConnector.RequestCharacterList();

			switch (s_returnReason)
			{
			case LoginReturnReason::EnterWorldFailed:
				FrameManager::Get().TriggerLuaEvent("REQUEST_CHAR_LIST", "WORLD_SERVER_DOWN");
				break;
			case LoginReturnReason::WorldConnectionLost:
				FrameManager::Get().TriggerLuaEvent("REQUEST_CHAR_LIST", "WORLD_CONNECTION_LOST");
				break;
			case LoginReturnReason::CharacterBeingSaved:
				FrameManager::Get().TriggerLuaEvent("REQUEST_CHAR_LIST", "CHARACTER_BEING_SAVED");
				break;
			case LoginReturnReason::Queued:
			case LoginReturnReason::NormalLogout:
			default:
				FrameManager::Get().TriggerLuaEvent("REQUEST_CHAR_LIST");
				break;
			}
		}
		else if (s_returnReason == LoginReturnReason::RealmDisconnected)
		{
			// Realm dropped while in-world — land on login screen and show an error. When the
			// server said why (an account signed in elsewhere, say), the reason is passed on so
			// the player gets that message instead of the generic one.
			if (s_kickReason)
			{
				FrameManager::Get().TriggerLuaEvent("GLUE_REALM_DISCONNECTED", static_cast<int32>(*s_kickReason));
			}
			else
			{
				FrameManager::Get().TriggerLuaEvent("GLUE_REALM_DISCONNECTED");
			}
		}

		// Reset reason so subsequent re-entries default to no error.
		s_returnReason = LoginReturnReason::NormalLogout;
		s_kickReason.reset();

		// Back from a world that never finished loading: the music of the last visit may still fade
		m_soundEntryPlayer.FinishMusicFade(MusicRestartFadeSeconds, GetAsyncTimeMs());

		// Play background music: a SoundEntry id can be configured through the LoginMusicSound
		// cvar; if unset or unresolvable, fall back to the built-in default so the login screen
		// is never silent.
		m_musicChannel = InvalidChannel;
		if (const ConsoleVar* loginMusicVar = ConsoleVarMgr::FindConsoleVar("LoginMusicSound"))
		{
			if (const uint32 soundId = static_cast<uint32>(loginMusicVar->GetIntValue()); soundId != 0)
			{
				m_musicChannel = m_soundEntryPlayer.PlayEntry(soundId);
			}
		}

		if (m_musicChannel == InvalidChannel)
		{
			m_musicSound = m_audio.CreateLoopedStream("Sound/Music/Genesis.ogg");
			m_audio.PlaySound(m_musicSound, &m_musicChannel, 1.0f, SoundCategory::Music);
		}

		// Ensure the loading screen is hidden
		LoadingScreen::Hide();
	}

	void LoginState::OnLeave()
	{
		// Faded by the mixer: entering the world blocks this thread right after
		m_soundEntryPlayer.FadeOutMusic(m_musicChannel, MusicFadeOutSeconds, GetAsyncTimeMs());
		m_musicChannel = InvalidChannel;
		m_musicSound = InvalidSound;

		Console::UnregisterCommand("login");
		Console::UnregisterCommand("enterworld");
		m_enterWorldRequested = false;

		m_realmConnector.ClearPacketHandler(game::realm_client_packet::CharCreateResponse);
		m_realmConnector.ClearPacketHandler(game::realm_client_packet::CharacterNameChecked);

		// Disconnect all active connections
		m_loginConnections.disconnect();

		m_loginConnector.resetListener();
		m_loginConnector.close();

		// No longer draw current layer
		Screen::RemoveLayer(m_paintLayer);

		FrameManager::Get().ResetTopFrame();
	}

	std::string_view LoginState::GetName() const
	{
		return Name;
	}

	void LoginState::OnPaint()
	{
		// Render the logo frame ui
		FrameManager::Get().Draw();
	}

	void LoginState::OnAuthenticationResult(const auth::AuthResult result)
	{
		if (result != auth::auth_result::Success)
		{
			FrameManager::Get().TriggerLuaEvent("AUTH_FAILED", static_cast<int32>(result));
			
			// Close the connection after notifying the UI about the error
			m_loginConnector.close();
		}
		else
		{
			// Setup realm connector for connection
			m_realmConnector.SetLoginData(m_loginConnector.GetAccountName(), m_loginConnector.GetSessionKey());

			// Only the first realm list after a login may jump straight into the last realm. Later
			// lists are periodic refreshes of a realm list the player is looking at (for example after
			// cancelling that very connection attempt) and must not pull them out of it.
			m_autoConnectToLastRealm = true;

			// Successfully authenticated
			FrameManager::Get().TriggerLuaEvent("AUTH_SUCCESS");
		}
	}

	void LoginState::OnCharListUpdated()
	{
		m_charSelect.OnCharacterListUpdated();

		FrameManager::Get().TriggerLuaEvent("CHAR_LIST");

		m_charListReceived = true;
		ProcessLoginQueue();
		TryEnterWorld();
	}

	void LoginState::ProcessLoginQueue()
	{
		LoginQueueState& queue = m_realmConnector.GetLoginQueue();
		if (!m_charListReceived || queue.GetPosition() == 0)
		{
			return;
		}

		if (!queue.IsPlaceReady())
		{
			FrameManager::Get().TriggerLuaEvent("LOGIN_QUEUE_STATUS", static_cast<int32>(queue.GetPosition()));
			return;
		}

		// The place is held for the character that waited, whichever is selected by now.
		if (!m_charSelect.SelectCharacterByGuid(queue.TakePlace()))
		{
			WLOG("The character that waited for a place is not in the character list any more");
			m_realmConnector.LeaveLoginQueue();
			FrameManager::Get().TriggerLuaEvent("CHAR_LIST");
			return;
		}

		FrameManager::Get().TriggerLuaEvent("LOGIN_QUEUE_READY");
	}

	void LoginState::ConsoleCommand_EnterWorld(const std::string& cmd, const std::string& arguments)
	{
		m_enterWorldRequested = true;
		TryEnterWorld();
	}

	void LoginState::TryEnterWorld()
	{
		if (!m_enterWorldRequested || !m_charListReceived || !m_realmConnector.IsConnected())
		{
			return;
		}

		m_enterWorldRequested = false;

		// The character screen decides: it knows the selection and whether that character may enter.
		FrameManager::Get().TriggerLuaEvent("ENTER_WORLD_REQUESTED");
	}

	bool LoginState::OnKeyDown(const int32 key, bool repeat)
	{
		constexpr int32 enterKey = 0x0D;
		if (key == enterKey && !repeat && m_charListReceived && m_realmConnector.IsConnected())
		{
			FrameManager::Get().TriggerLuaEvent("ENTER_WORLD_REQUESTED");
		}

		// Screens without a focused text field (the realm list) drive keyboard navigation from Lua.
		FrameManager::Get().TriggerLuaEvent("GLUE_KEY_DOWN", key, repeat);

		return true;
	}

	PacketParseResult LoginState::OnCharCreationResponse(game::IncomingPacket& packet)
	{
		game::CharCreateResult result;
		if (!(packet >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}

		FrameManager::Get().TriggerLuaEvent("CHAR_CREATION_FAILED", static_cast<uint8>(result));
		return PacketParseResult::Pass;
	}

	PacketParseResult LoginState::OnCharacterNameChecked(game::IncomingPacket& packet)
	{
		std::string name;
		uint8 result = 0;
		if (!(packet >> io::read_container<uint8>(name) >> io::read<uint8>(result)))
		{
			return PacketParseResult::Disconnect;
		}

		FrameManager::Get().TriggerLuaEvent("CHAR_NAME_CHECKED", name, static_cast<int32>(result));
		return PacketParseResult::Pass;
	}

	void LoginState::OnAccountKicked(const auth::SessionKickReason reason)
	{
		FrameManager::Get().TriggerLuaEvent("ACCOUNT_KICKED", static_cast<int32>(reason));
	}

	void LoginState::OnRealmDisconnected()
	{
		m_realmConnector.ClearPacketHandler(game::realm_client_packet::CharCreateResponse);
		m_realmConnector.ClearPacketHandler(game::realm_client_packet::CharacterNameChecked);

		// The realm tells us why before closing the connection when it terminated the session
		// deliberately. Nothing to pass on for an ordinary drop.
		if (const auto kickReason = m_realmConnector.GetKickReason())
		{
			FrameManager::Get().TriggerLuaEvent("REALM_DISCONNECTED", static_cast<int32>(*kickReason));
			return;
		}

		FrameManager::Get().TriggerLuaEvent("REALM_DISCONNECTED");
	}

	void LoginState::QueueRealmListRequestTimer()
	{
		if (!m_loginConnector.IsConnected())
		{
			return;
		}

		if (m_realmConnector.IsConnected())
		{
			return;
		}
		
		m_timers.AddEvent(GetAsyncTimeMs() + constants::OneSecond * 10, *this, &LoginState::OnRealmListTimer);
	}

	void LoginState::OnRealmListTimer()
	{
		if (m_realmConnector.IsConnected())
		{
			return;
		}

		m_loginConnector.SendRealmListRequest();
	}

	void LoginState::OnRealmListUpdated()
	{
		const bool autoConnect = m_autoConnectToLastRealm;
		m_autoConnectToLastRealm = false;

		if (autoConnect)
		{
			const auto& realms = m_loginConnector.GetRealms();
			std::vector<uint32> realmIds;
			for (const RealmData& realm : realms)
			{
				realmIds.push_back(realm.id);
			}

			const int32 lastRealmId = s_lastRealmVar == nullptr ? -1 : s_lastRealmVar->GetIntValue();
			if (const std::optional<uint32> realmId = ChooseAutoConnectRealm(realmIds, lastRealmId))
			{
				const auto it = std::find_if(realms.begin(), realms.end(), [&realmId](const RealmData& realm)
				{
					return realm.id == *realmId;
				});

				ILOG("Connecting to realm " << it->name << "...");
				m_realmConnector.ConnectToRealm(*it);

				FrameManager::Get().TriggerLuaEvent("CONNECTING_TO_REALM");
				return;
			}
		}
		
		DLOG("Refreshing realm list UI");

		FrameManager::Get().TriggerLuaEvent("REALM_LIST");
		QueueRealmListRequestTimer();

	}
	
	void LoginState::OnRealmAuthenticationResult(const uint8 result)
	{
		if (result != auth::auth_result::Success)
		{
			ELOG("Error on realm authentication...");
			FrameManager::Get().TriggerLuaEvent("REALM_AUTH_FAILED", static_cast<int32>(result));
		}
		else
		{
			m_realmConnector.RegisterPacketHandler(game::realm_client_packet::CharCreateResponse, *this, &LoginState::OnCharCreationResponse);
			m_realmConnector.RegisterPacketHandler(game::realm_client_packet::CharacterNameChecked, *this, &LoginState::OnCharacterNameChecked);

			ASSERT(s_lastRealmVar);
			s_lastRealmVar->Set(static_cast<int32>(m_realmConnector.GetRealmId()));

			m_discord.NotifyRealmChanged(m_realmConnector.GetRealmName());

			FrameManager::Get().TriggerLuaEvent("REALM_AUTH_SUCCESS");
		}
	}
}

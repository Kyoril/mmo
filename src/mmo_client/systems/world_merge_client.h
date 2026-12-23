// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "net/realm_connector.h"

struct lua_State;

namespace mmo
{
	/// Keeps what the realm has told about the closing of the world the character is in, and gives the UI
	/// scripts what they need to show it. The notice itself is defined in the UI scripts
	/// (Interface/GameUI/WorldMergeFrame). It is kept here, so it survives a UI reload.
	///
	/// Script events: WORLD_MERGE_CHANGED, when the notice appeared, changed or is over.
	/// WORLD_MERGE_GROUP_SWITCH(name), when a group member switches already.
	class WorldMergeClient final : public NonCopyable
	{
	public:
		explicit WorldMergeClient(RealmConnector& connector);

	public:
		/// Registers the packet handler.
		void Initialize();

		/// Unregisters the packet handler and forgets the notice. Called when the character leaves the world.
		void Shutdown();

		/// Registers the script API.
		void RegisterScriptFunctions(lua_State* lua);

	private:
		PacketParseResult OnWorldClosing(game::IncomingPacket& packet);

		/// Seconds until the world closes, 0 if the time is up and -1 if it does not close.
		[[nodiscard]] int32 GetRemainingSeconds() const;

		/// Asks the realm to switch as soon as the character is free. Does nothing if that was asked already.
		void SwitchNow();

		void Forget();

	private:
		RealmConnector& m_connector;
		RealmConnector::PacketHandlerHandleContainer m_handlers;
		bool m_isClosing = false;
		bool m_isSwitchPending = false;
		GameTime m_closesAt = 0;
	};
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"

namespace mmo
{
	class PlayerManager;
	class RealmState;

	/// The sessions' side of what concerns the whole realm. Keeps this worker's copy of it up to date, tells the
	/// players when something changes, and takes the commands of game masters.
	class OperationsModule final : public RealmModule
	{
	public:
		/// @param state This worker's copy. Filled as soon as the service answers.
		explicit OperationsModule(MessageBus& bus, PlayerManager& playerManager, RealmState& state);

	public:
		[[nodiscard]] const char* GetName() const override { return "Operations"; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

	private:
		void OnMotdChanged(const String& text);
		void OnShutdownAnnounced(uint32 seconds);
		void OnSubsystemSwitched(uint8 id, bool isEnabled);

		/// Needs the rights of an operator. Available in every build.
		PacketParseResult OnGmShutdown(const Player& player, game::IncomingPacket& packet);

#if MMO_WITH_DEV_COMMANDS
		PacketParseResult OnCheatSetTimeOfDay(const Player& player, game::IncomingPacket& packet);
		PacketParseResult OnCheatSetSubsystem(const Player& player, game::IncomingPacket& packet);
#endif

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
		RealmState& m_state;
	};
}

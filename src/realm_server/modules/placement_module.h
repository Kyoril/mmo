// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"
#include "services/placement/placement_messages.h"

namespace mmo
{
	class GroupSessions;
	class PlayerManager;
	class WorldManager;

	namespace proto
	{
		class Project;
	}

	/// The sessions' side of the shards and dungeons. The placement service decides where characters play; this module
	/// passes its orders on to the sessions, and to it what players and game masters want. The way into the world itself is
	/// up to Player.
	class PlacementModule final : public RealmModule
	{
	public:
		explicit PlacementModule(MessageBus& bus, PlayerManager& playerManager, WorldManager& worldManager, const GroupSessions& groups, const proto::Project& project);

	public:
		[[nodiscard]] const char* GetName() const override { return "Placement"; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		/// @copydoc RealmModule::OnHubReturned
		void OnHubReturned(Player& player) override;

	private:
		/// Handlers of game master commands may only be called for those who may use them.
		using CommandHandler = PacketParseResult (PlacementModule::*)(Player&, game::IncomingPacket&);

		void OnQueueMoved(const QueueMoved& message);
		void OnShardClosing(const ShardClosing& message);
		void OnInstancesReset(const InstancesReset& message);

		PacketParseResult OnResetInstances(const Player& player);
		PacketParseResult OnSwitchWorldNow(const Player& player);
		PacketParseResult OnShardList(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnShardGoto(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnShardClose(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnShardDrain(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnNodeList(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnNodeRetire(Player& player, game::IncomingPacket& packet);
		PacketParseResult OnNodeRetireCancel(Player& player, game::IncomingPacket& packet);

		/// Gets the player whose character stays under this number, or nullptr if that is over.
		[[nodiscard]] Player* FindPlayer(uint64 character, uint64 session) const;

		/// Gets a world node by its name.
		/// @returns 0 if there is none.
		[[nodiscard]] NodeId FindNode(const String& name) const;

		/// Asks placement on behalf of a game master, who hears it if there is no answer.
		/// @param answered Called with the player and the answer, unless the player left the world meanwhile.
		template<class T, class Answered>
		void Ask(Player& player, T request, Answered answered);

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
		WorldManager& m_worldManager;
		const GroupSessions& m_groups;
		const proto::Project& m_project;
	};
}

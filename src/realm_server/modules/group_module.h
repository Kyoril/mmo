// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"
#include "services/groups/group_messages.h"
#include "sessions/group_sessions.h"

namespace mmo
{
	class PlayerManager;

	/// The sessions' side of the groups. The group service owns the groups and decides who may do what; this module
	/// passes on what the clients want and shows clients and world nodes what the service says.
	///
	/// Chat, pings and how members are doing go from worker to worker, without the service.
	class GroupModule final : public RealmModule
	{
	public:
		/// @param sessions The groups of this worker. The module keeps them up to date.
		explicit GroupModule(MessageBus& bus, PlayerManager& playerManager, GroupSessions& sessions);

	public:
		[[nodiscard]] const char* GetName() const override { return "Group"; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		void OnCharacterLoading(Player& player, uint64 characterGuid, std::function<void()> loaded) override;

		void OnLoadingAborted(Player& player, uint64 characterGuid) override;

		/// @copydoc RealmModule::OnHubReturned
		void OnHubReturned(Player& player) override;

		void OnEnteredWorld(Player& player) override;

		void OnWorldChanged(Player& player, World& world) override;

		void OnLeftWorld(Player& player) override;

		void OnStatsReported(Player& player, const std::vector<uint64>& nearbyMembers) override;

		bool OnChatMessage(Player& player, ChatType type, const String& message) override;

	private:
		PacketParseResult OnSetLoot(const Player& player, game::IncomingPacket& packet);
		PacketParseResult OnPing(const Player& player, game::IncomingPacket& packet);

		void OnRoster(const GroupRoster& roster);
		void OnDisbanded(const GroupDisbanded& message);
		void OnInvitation(const GroupInvitation& message);
		void OnInvitationDeclined(const GroupInvitationDeclined& message);
		void OnResult(const GroupResult& message);
		void OnMemberStats(WorkerId worker, const GroupMemberStats& message);
		void OnText(const GroupText& message);
		void OnPingReceived(const GroupPing& message);

		/// Tells a world node the group of a character it has just got.
		void ShowGroupToWorld(const Player& player, World& world) const;

		template<class T>
		void SendToService(T message)
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Groups), std::move(message));
		}

		/// Sends a message to every worker that plays members of the character's group.
		/// @param except Members who do not need it.
		/// @returns false if there is nobody to send it to.
		template<class T>
		bool SendToGroup(uint64 character, const T& message, const std::vector<uint64>& except = {});

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
		GroupSessions& m_sessions;
	};
}

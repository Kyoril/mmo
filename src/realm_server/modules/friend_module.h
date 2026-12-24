// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"
#include "services/friends/friend_messages.h"

namespace mmo
{
	class PlayerManager;

	/// The sessions' side of the friend lists. The friend service owns the lists; this module passes on what the
	/// clients want and shows them what the service says.
	///
	/// While the FRIENDS subsystem is off, every friend request is answered with
	/// friend_command_result::Disabled and no lists or online notifications are sent.
	class FriendModule final : public RealmModule
	{
	public:
		explicit FriendModule(MessageBus& bus, PlayerManager& playerManager);

	public:
		[[nodiscard]] const char* GetName() const override { return "Friends"; }

		[[nodiscard]] std::optional<game::Subsystem> GetSubsystem() const override { return game::subsystem::Friends; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		void OnCharacterLoading(Player& player, uint64 characterGuid, std::function<void()> loaded) override;

		void OnLoadingAborted(Player& player, uint64 characterGuid) override;

	private:
		PacketParseResult OnFriendInvite(Player& player, game::IncomingPacket& packet);

		PacketParseResult OnFriendRemove(Player& player, game::IncomingPacket& packet);

		PacketParseResult OnFriendListRequest(Player& player);

		void OnFriendList(const FriendList& message);
		void OnFriendResult(const FriendResult& message);
		void OnFriendStatus(const FriendStatus& message);

		/// Gets the player of a character who may be told about friends now, or nullptr.
		[[nodiscard]] Player* FindPlayer(uint64 characterGuid) const;

		template<class T>
		void SendToService(T message)
		{
			m_bus.Send(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Friends), std::move(message));
		}

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
	};

	/// Sends a friend command result to the player's client.
	void SendFriendCommandResult(Player& player, uint8 result, const String& playerName);
}

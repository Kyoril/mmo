// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_module.h"

#include "messaging/message_bus.h"
#include "sessions/channel_sessions.h"

namespace mmo
{
	class PlayerManager;

	/// The sessions' side of the chat channels. The channel service decides who is in which channel and what is
	/// delivered; this module passes on what the clients want and shows them what the service says.
	class ChannelModule final : public RealmModule
	{
	public:
		explicit ChannelModule(MessageBus& bus, PlayerManager& playerManager);

	public:
		[[nodiscard]] const char* GetName() const override { return "Channels"; }

		void RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers) override;

		/// @copydoc RealmModule::OnHubReturned
		void OnHubReturned(Player& player) override;

		void OnEnteredWorld(Player& player) override;

		void OnLeftWorld(Player& player) override;

	private:
		PacketParseResult OnJoin(const Player& player, game::IncomingPacket& packet);
		PacketParseResult OnLeave(const Player& player, game::IncomingPacket& packet);

		void OnChannelsEntered(const ChannelsEntered& message);
		void OnChannelChanged(const ChannelChanged& message);
		void OnChannelTexts(const ChannelTexts& message);

		/// Gets the session a message of the service is meant for.
		/// @returns nullptr if it is gone or plays another character now.
		[[nodiscard]] Player* FindPlayer(uint64 character, uint64 session) const;

		template<class T>
		void SendToService(T message)
		{
			m_bus.Send(m_bus.GetWorker(), Endpoint::Service(ServiceId::Channels), std::move(message));
		}

	private:
		MessageBus& m_bus;
		PlayerManager& m_playerManager;
		ChannelSessions m_sessions;
	};
}

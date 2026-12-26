// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "channel_module.h"

#include "sessions/player_manager.h"

#include "game/chat_type.h"
#include "game_protocol/game_protocol.h"

namespace mmo
{
	ChannelModule::ChannelModule(MessageBus& bus, PlayerManager& playerManager)
		: m_bus(bus)
		, m_playerManager(playerManager)
	{
		const Endpoint self = bus.GetWorker();
		bus.Handle<ChannelsEntered>(self, [this](Endpoint, const ChannelsEntered& message) { OnChannelsEntered(message); });
		bus.Handle<ChannelChanged>(self, [this](Endpoint, const ChannelChanged& message) { OnChannelChanged(message); });
		bus.Handle<ChannelTexts>(self, [this](Endpoint, const ChannelTexts& message) { OnChannelTexts(message); });
	}

	void ChannelModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		handlers += player.RegisterServiceHandler(game::client_realm_packet::ChannelJoin, [this, &player](game::IncomingPacket& packet)
		{
			return OnJoin(player, packet);
		});
		handlers += player.RegisterServiceHandler(game::client_realm_packet::ChannelLeave, [this, &player](game::IncomingPacket& packet)
		{
			return OnLeave(player, packet);
		});
	}

	void ChannelModule::OnEnteredWorld(Player& player)
	{
		// Once per login is enough: entering again would give the character another room.
		if (!m_sessions.Begin(player.GetCharacterGuid(), player.GetSessionId()))
		{
			return;
		}

		SendToService(EnterChannels{ player.GetCharacterGuid(), player.GetSessionId(), player.GetCharacterData().groupId, static_cast<uint8>(player.GetLocale()) });
	}

	void ChannelModule::OnLeftWorld(Player& player)
	{
		// The service hears from the directory that the character is offline.
		m_sessions.Remove(player.GetCharacterGuid(), player.GetSessionId());
	}

	PacketParseResult ChannelModule::OnJoin(const Player& player, game::IncomingPacket& packet)
	{
		String name;
		if (!(packet >> io::read_container<uint8>(name)))
		{
			return PacketParseResult::Disconnect;
		}

		if (player.HasCharacterGuid())
		{
			SendToService(JoinChannel{ player.GetCharacterGuid(), std::move(name) });
		}
		return PacketParseResult::Pass;
	}

	PacketParseResult ChannelModule::OnLeave(const Player& player, game::IncomingPacket& packet)
	{
		uint32 channel = 0;
		if (!(packet >> io::read<uint32>(channel)))
		{
			return PacketParseResult::Disconnect;
		}

		if (player.HasCharacterGuid())
		{
			SendToService(LeaveChannel{ player.GetCharacterGuid(), channel });
		}
		return PacketParseResult::Pass;
	}

	void ChannelModule::OnChannelsEntered(const ChannelsEntered& message)
	{
		Player* const player = FindPlayer(message.character, message.session);
		if (!player)
		{
			return;
		}

		m_sessions.Enter(message.character, message.channels);
		player->SendPacket([&message](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ChannelList);
			packet << io::write<uint8>(message.channels.size());
			for (const ChannelEntry& entry : message.channels)
			{
				packet
					<< io::write<uint32>(entry.channel)
					<< io::write_dynamic_range<uint8>(entry.name)
					<< io::write<uint32>(entry.flags);
			}
			packet.Finish();
		});
	}

	void ChannelModule::OnChannelChanged(const ChannelChanged& message)
	{
		Player* const player = FindPlayer(message.character, message.session);
		if (!player)
		{
			return;
		}

		if (message.kind == game::channel_notify::Joined)
		{
			m_sessions.Join(message.character, message.entry);
		}
		else if (message.kind == game::channel_notify::Left)
		{
			m_sessions.Leave(message.character, message.entry.channel);
		}

		player->SendPacket([&message](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::ChannelNotify);
			packet
				<< io::write<uint8>(message.kind)
				<< io::write<uint32>(message.entry.channel)
				<< io::write_dynamic_range<uint8>(message.entry.name);
			packet.Finish();
		});
	}

	void ChannelModule::OnChannelTexts(const ChannelTexts& message)
	{
		for (const uint64 character : m_sessions.GetMembers(message.channel, message.room))
		{
			Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
			if (!player)
			{
				continue;
			}

			player->SendPackets([&message](const auto& write)
			{
				for (const ChannelText& text : message.texts)
				{
					write([&message, &text](game::OutgoingPacket& packet)
					{
						packet.Start(game::realm_client_packet::ChatMessage);
						packet
							<< io::write_packed_guid(text.sender)
							<< io::write<uint8>(ChatType::Channel)
							<< io::write_range(text.text)
							<< io::write<uint8>(0)  // String terminator
							<< io::write<uint8>(0)  // Chat flags
							<< io::write<uint32>(message.channel);
						packet.Finish();
					});
				}
			});
		}
	}

	Player* ChannelModule::FindPlayer(const uint64 character, const uint64 session) const
	{
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(character);
		return player && player->GetSessionId() == session ? player : nullptr;
	}

	void ChannelModule::OnHubReturned(Player& player)
	{
		if (player.HasCharacterGuid() && player.IsInGame())
		{
			SendToService(EnterChannels{ player.GetCharacterGuid(), player.GetSessionId(), player.GetCharacterData().groupId, static_cast<uint8>(player.GetLocale()), m_sessions.GetChannels(player.GetCharacterGuid()) });
		}
	}
}

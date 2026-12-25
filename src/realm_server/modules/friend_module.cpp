// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "friend_module.h"

#include "sessions/player_manager.h"

#include "log/default_log_levels.h"

namespace mmo
{
	FriendModule::FriendModule(MessageBus& bus, PlayerManager& playerManager)
		: m_bus(bus)
		, m_playerManager(playerManager)
	{
		const Endpoint self = Endpoint::Worker(LocalWorker);
		bus.Handle<FriendList>(self, [this](Endpoint, const FriendList& message) { OnFriendList(message); });
		bus.Handle<FriendResult>(self, [this](Endpoint, const FriendResult& message) { OnFriendResult(message); });
		bus.Handle<FriendStatus>(self, [this](Endpoint, const FriendStatus& message) { OnFriendStatus(message); });
	}

	void FriendModule::RegisterPacketHandlers(Player& player, Player::PacketHandlerHandleContainer& handlers)
	{
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::FriendInvite, [this, &player](game::IncomingPacket& packet)
		{
			return OnFriendInvite(player, packet);
		});
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::FriendRemove, [this, &player](game::IncomingPacket& packet)
		{
			return OnFriendRemove(player, packet);
		});
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::FriendListRequest, [this, &player](game::IncomingPacket&)
		{
			return OnFriendListRequest(player);
		});

		// Friendships are one-sided and take effect immediately, so there is never an invite to
		// accept or decline. The opcodes stay on the wire; answering them quietly keeps an old
		// client's buttons from logging "unhandled packet" warnings.
		const auto ignore = [](game::IncomingPacket&) { return PacketParseResult::Pass; };
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::FriendAccept, ignore);
		handlers += player.RegisterAutoPacketHandler(game::client_realm_packet::FriendDecline, ignore);
	}

	void FriendModule::OnCharacterLoading(Player& player, const uint64 characterGuid, std::function<void()> loaded)
	{
		// The login waits for the list because friends count when the character gets its shard. The answer
		// itself is not needed: placement hears about the friends before it comes.
		m_bus.Request(Endpoint::Worker(LocalWorker), Endpoint::Service(ServiceId::Friends), OpenFriendList{ characterGuid, player.GetSessionId() },
			[characterGuid, loaded = std::move(loaded)](const std::optional<FriendListOpened>& answer)
			{
				if (!answer)
				{
					WLOG("Character " << characterGuid << " logs in without its friend list: no answer");
				}
				loaded();
			});
	}

	void FriendModule::OnLoadingAborted(Player& player, const uint64 characterGuid)
	{
		SendToService(CloseFriendList{ characterGuid, player.GetSessionId() });
	}

	PacketParseResult FriendModule::OnFriendInvite(Player& player, game::IncomingPacket& packet)
	{
		String targetName;
		if (!(packet >> io::read_container<uint8>(targetName)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!player.HasCharacterGuid())
		{
			return PacketParseResult::Pass;
		}

		if (!IsAvailableTo(player))
		{
			SendFriendCommandResult(player, game::friend_command_result::Disabled, targetName);
			return PacketParseResult::Pass;
		}

		SendToService(AddFriend{ player.GetCharacterGuid(), std::move(targetName) });
		return PacketParseResult::Pass;
	}

	PacketParseResult FriendModule::OnFriendRemove(Player& player, game::IncomingPacket& packet)
	{
		String friendName;
		if (!(packet >> io::read_container<uint8>(friendName)))
		{
			return PacketParseResult::Disconnect;
		}

		if (!player.HasCharacterGuid())
		{
			return PacketParseResult::Pass;
		}

		if (!IsAvailableTo(player))
		{
			SendFriendCommandResult(player, game::friend_command_result::Disabled, friendName);
			return PacketParseResult::Pass;
		}

		SendToService(RemoveFriend{ player.GetCharacterGuid(), std::move(friendName) });
		return PacketParseResult::Pass;
	}

	PacketParseResult FriendModule::OnFriendListRequest(Player& player)
	{
		if (!player.HasCharacterGuid())
		{
			return PacketParseResult::Pass;
		}

		if (!IsAvailableTo(player))
		{
			SendFriendCommandResult(player, game::friend_command_result::Disabled, String());
			return PacketParseResult::Pass;
		}

		SendToService(AskFriendList{ player.GetCharacterGuid() });
		return PacketParseResult::Pass;
	}

	void FriendModule::OnFriendList(const FriendList& message)
	{
		Player* const player = FindPlayer(message.character);
		if (!player)
		{
			return;
		}

		player->SendPacket([&message](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::FriendListUpdate);
			packet << io::write<uint16>(message.friends.size());
			for (const FriendEntry& entry : message.friends)
			{
				packet
					<< io::write<uint64>(entry.character)
					<< io::write_dynamic_range<uint8>(entry.name)
					<< io::write<uint32>(entry.level)
					<< io::write<uint32>(entry.raceId)
					<< io::write<uint32>(entry.classId)
					<< io::write<uint8>(entry.isOnline);
			}
			packet.Finish();
		});
	}

	void FriendModule::OnFriendResult(const FriendResult& message)
	{
		if (Player* const player = FindPlayer(message.character))
		{
			SendFriendCommandResult(*player, message.result, message.name);
		}
	}

	void FriendModule::OnFriendStatus(const FriendStatus& message)
	{
		for (const uint64 recipient : message.recipients)
		{
			if (Player* const player = FindPlayer(recipient))
			{
				player->SendPacket([&message](game::OutgoingPacket& packet)
				{
					packet.Start(game::realm_client_packet::FriendStatusChange);
					packet << io::write<uint64>(message.character) << io::write<uint8>(message.isOnline);
					packet.Finish();
				});
			}
		}
	}

	Player* FriendModule::FindPlayer(const uint64 characterGuid) const
	{
		Player* const player = m_playerManager.GetPlayerByCharacterGuid(characterGuid);
		return player && IsAvailableTo(*player) ? player : nullptr;
	}

	void SendFriendCommandResult(Player& player, const uint8 result, const String& playerName)
	{
		player.SendPacket([result, &playerName](game::OutgoingPacket& packet)
		{
			packet.Start(game::realm_client_packet::FriendCommandResult);
			packet << io::write<uint8>(result);
			packet << io::write_dynamic_range<uint8>(playerName);
			packet.Finish();
		});
	}
}

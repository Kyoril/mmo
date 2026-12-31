// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player.h"

#include "game/bag_slots.h"
#include "game_server/objects/game_player_s.h"

namespace mmo
{
	void Player::OnBuyBagSlot(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint8 kindValue = 0;
		uint8 expectedCount = 0;
		if (!(contentReader >> io::read<uint8>(kindValue) >> io::read<uint8>(expectedCount)))
		{
			ELOG("Failed to read BuyBagSlot packet!");
			return;
		}

		if (kindValue >= bag_slot_kind::Count_)
		{
			WLOG("Player " << m_character->GetName() << " wants to buy a bag slot of unknown kind " << static_cast<uint32>(kindValue));
			return;
		}

		// Without the world the purchase would not be saved at once.
		const auto kind = static_cast<bag_slot_kind::Type>(kindValue);
		const buy_bag_slot_result::Type result = m_spawned ? m_character->BuyBagSlot(kind, expectedCount) : buy_bag_slot_result::NotNow;
		if (result == buy_bag_slot_result::Ok)
		{
			// Stores gold and slot together, and before the client can put a bag there: saves are written in the order they are sent.
			SaveIfChanged();
		}
		SendBuyBagSlotResult(kind, result);
	}

	void Player::OnSetLootToRealmBags(uint16 opCode, uint32 size, io::Reader& contentReader)
	{
		uint8 enabled = 0;
		if (!(contentReader >> io::read<uint8>(enabled)))
		{
			ELOG("Failed to read SetLootToRealmBags packet!");
			return;
		}

		// Stored with the next save. The client sees the player field change.
		if (!m_character->SetLootToRealmBags(enabled != 0))
		{
			WLOG("Player " << m_character->GetName() << " wants loot in realm bags without having a slot for one");
		}
	}

	void Player::SendBuyBagSlotResult(const bag_slot_kind::Type kind, const buy_bag_slot_result::Type result)
	{
		SendPacket([kind, result, this](game::OutgoingPacket& packet)
			{
				packet.Start(game::realm_client_packet::BuyBagSlotResult);
				packet
					<< io::write<uint8>(kind)
					<< io::write<uint8>(result)
					<< io::write<uint8>(m_character->GetBagSlotCount(kind));
				packet.Finish();
			});
	}
}

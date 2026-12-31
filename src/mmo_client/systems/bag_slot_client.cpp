// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "bag_slot_client.h"

#include "frame_ui/frame_mgr.h"
#include "game/object_type_id.h"
#include "game_client/object_mgr.h"

#include "luabind_lambda.h"

#include <algorithm>

namespace mmo
{
	BagSlotClient::BagSlotClient(RealmConnector& connector)
		: m_realmConnector(connector)
	{
	}

	BagSlotClient::~BagSlotClient()
		= default;

	void BagSlotClient::Initialize()
	{
		ASSERT(m_packetHandlerConnections.IsEmpty());

		m_confirmedCounts.fill(0);
		m_chosenLootToRealmBags.reset();

		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::BuyBagSlotResult, *this, &BagSlotClient::OnBuyBagSlotResult);
	}

	void BagSlotClient::Shutdown()
	{
		m_packetHandlerConnections.Clear();
	}

	void BagSlotClient::RegisterScriptFunctions(lua_State* lua)
	{
		LUABIND_MODULE(lua,
			luabind::def_lambda("GetNumBagSlots", [this]() -> uint32 { return player_inventory_slots::Count_ + GetBoughtSlotCount(bag_slot_kind::Character); }),
			luabind::def_lambda("GetNumRealmBagSlots", [this]() -> uint32 { return GetBoughtSlotCount(bag_slot_kind::Realm); }),
			luabind::def_lambda("GetNextBagSlotPrice", [this](const int32 kind) -> uint32
			{
				return kind >= 0 && kind < bag_slot_kind::Count_ ? GetNextSlotPrice(static_cast<bag_slot_kind::Type>(kind)) : 0;
			}),
			luabind::def_lambda("BuyBagSlot", [this](const int32 kind)
			{
				if (kind < 0 || kind >= bag_slot_kind::Count_)
				{
					ELOG("BuyBagSlot: Unknown kind of bag slot " << kind);
					return;
				}

				BuyBagSlot(static_cast<bag_slot_kind::Type>(kind));
			}),
			luabind::def_lambda("IsLootToRealmBags", [this]() -> bool { return IsLootToRealmBags(); }),
			luabind::def_lambda("SetLootToRealmBags", [this](const bool enabled) { SetLootToRealmBags(enabled); })
		);

		lua_pushinteger(lua, bag_slot_kind::Character);
		lua_setglobal(lua, "BAG_SLOT_CHARACTER");
		lua_pushinteger(lua, bag_slot_kind::Realm);
		lua_setglobal(lua, "BAG_SLOT_REALM");
	}

	void BagSlotClient::BuyBagSlot(const bag_slot_kind::Type kind) const
	{
		m_realmConnector.BuyBagSlot(kind, GetBoughtSlotCount(kind));
	}

	uint8 BagSlotClient::GetBoughtSlotCount(const bag_slot_kind::Type kind) const
	{
		const uint8 confirmed = m_confirmedCounts[kind];

		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			return confirmed;
		}

		const uint32 field = kind == bag_slot_kind::Realm ? object_fields::RealmBagSlotCount : object_fields::ExtraBagSlotCount;
		return std::max(confirmed, static_cast<uint8>(player->Get<uint32>(field)));
	}

	uint32 BagSlotClient::GetNextSlotPrice(const bag_slot_kind::Type kind) const
	{
		return GetBagSlotPrice(kind, GetBoughtSlotCount(kind));
	}

	bool BagSlotClient::IsLootToRealmBags() const
	{
		if (m_chosenLootToRealmBags)
		{
			return *m_chosenLootToRealmBags;
		}

		const auto player = ObjectMgr::GetActivePlayer();
		return player && player->Get<uint32>(object_fields::LootToRealmBags) != 0;
	}

	void BagSlotClient::SetLootToRealmBags(const bool enabled)
	{
		// The server would refuse it, and the option would show something else than it does.
		if (GetBoughtSlotCount(bag_slot_kind::Realm) == 0)
		{
			return;
		}

		m_chosenLootToRealmBags = enabled;
		m_realmConnector.SetLootToRealmBags(enabled);
	}

	PacketParseResult BagSlotClient::OnBuyBagSlotResult(game::IncomingPacket& packet)
	{
		uint8 kindValue;
		uint8 result;
		uint8 slotCount;
		if (!(packet >> io::read<uint8>(kindValue) >> io::read<uint8>(result) >> io::read<uint8>(slotCount)))
		{
			ELOG("Failed to read BuyBagSlotResult packet!");
			return PacketParseResult::Disconnect;
		}

		if (kindValue >= bag_slot_kind::Count_)
		{
			ELOG("Received BuyBagSlotResult for unknown kind of bag slot " << static_cast<uint32>(kindValue));
			return PacketParseResult::Disconnect;
		}

		const auto kind = static_cast<bag_slot_kind::Type>(kindValue);
		const uint8 previousCount = GetBoughtSlotCount(kind);
		m_confirmedCounts[kind] = slotCount;

		if (GetBoughtSlotCount(kind) != previousCount)
		{
			FrameManager::Get().TriggerLuaEvent("BAG_SLOTS_CHANGED");
		}

		switch (result)
		{
		case buy_bag_slot_result::AllBought:
			FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "ERR_BAG_SLOT_ALL_BOUGHT");
			break;
		case buy_bag_slot_result::NotEnoughMoney:
			FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "ERR_BAG_SLOT_NOT_ENOUGH_MONEY");
			break;
		case buy_bag_slot_result::NotNow:
			FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "ERR_BAG_SLOT_NOT_NOW");
			break;
		case buy_bag_slot_result::Ok:
		case buy_bag_slot_result::OutOfDate:
			// The new number of slots says it all.
			break;
		}

		return PacketParseResult::Pass;
	}
}

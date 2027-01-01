
#include "loot_client.h"
#include "game_client/game_object_c.h"
#include "net/realm_connector.h"
#include "frame_ui/frame_mgr.h"
#include "game/loot.h"

namespace mmo
{
	void LootClient::Initialize()
	{
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootResponse, *this, &LootClient::OnLootResponse);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootReleaseResponse, *this, &LootClient::OnLootReleaseResponse);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootMoneyNotify, *this, &LootClient::OnLootMoneyNotify);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootClearMoney, *this, &LootClient::OnLootClearMoney);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootRemoved, *this, &LootClient::OnLootRemoved);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootItemNotify, *this, &LootClient::OnLootItemNotify);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::StartLootRoll, *this, &LootClient::OnStartLootRoll);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootRollWon, *this, &LootClient::OnLootRollWon);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootAllPassed, *this, &LootClient::OnLootAllPassed);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::LootRollResult, *this, &LootClient::OnLootRollResult);
		m_packetHandlerConnections += m_realmConnector.RegisterAutoPacketHandler(game::realm_client_packet::MasterLootResult, *this, &LootClient::OnMasterLootResult);
	}

	const char* LootClient::GetLootErrorKey(const uint8 lootError)
	{
		switch (lootError)
		{
		case loot_error::DidntKill:			return "ERR_LOOT_DIDNT_KILL";
		case loot_error::TooFar:			return "ERR_TOO_FAR_AWAY_TO_LOOT";
		case loot_error::BadFacing:			return "ERR_LOOT_BAD_FACING";
		case loot_error::NotStanding:		return "ERR_LOOT_NOT_STANDING";
		case loot_error::Stunned:			return "ERR_LOOT_STUNNED";
		case loot_error::PlayerNotFound:	return "ERR_LOOT_PLAYER_NOT_FOUND";
		case loot_error::MasterInvFull:		return "ERR_LOOT_MASTER_INV_FULL";
		case loot_error::MasterUniqueItem:	return "ERR_LOOT_MASTER_UNIQUE_ITEM";
		case loot_error::MasterOther:		return "ERR_LOOT_MASTER_OTHER";
		default:							return "ERR_LOOT_LOCKED";
		}
	}

	void LootClient::SendMasterLootItem(const uint8 slot, const uint64 targetGuid)
	{
		if (m_requestedLootObject == 0)
		{
			return;
		}

		m_realmConnector.sendSinglePacket([slot, targetGuid](game::OutgoingPacket& packet)
		{
			packet.Start(game::client_realm_packet::MasterLootItem);
			packet
				<< io::write<uint8>(slot)
				<< io::write<uint64>(targetGuid);
			packet.Finish();
		});
	}

	PacketParseResult LootClient::OnMasterLootResult(game::IncomingPacket& packet)
	{
		uint8 lootError = 0;
		if (!(packet >> io::read<uint8>(lootError)))
		{
			return PacketParseResult::Disconnect;
		}

		FrameManager::Get().TriggerLuaEvent("GAME_ERROR", GetLootErrorKey(lootError));
		return PacketParseResult::Pass;
	}

	void LootClient::Shutdown()
	{
		m_packetHandlerConnections.Clear();
		m_requestedLootObject = 0;
		m_lootMoney = 0;
		m_lootMoneyString.clear();
		m_lootItems.clear();
		m_activeRolls.clear();

		// Item queries without an answer are dropped with the world. Still counted, they would keep the
		// loot window from opening in the next one.
		m_itemInfoMissing = 0;
	}

	LootClient::LootItem* LootClient::GetLootItem(uint32 index)
	{
		if (index < m_lootItems.size())
		{
			return &m_lootItems[index];
		}

		return nullptr;
	}

	LootClient::LootItem* LootClient::GetLootItemByServerSlot(const uint32 serverSlot)
	{
		return FindLootItemByServerSlot(m_lootItems, serverSlot);
	}

	int32 LootClient::GetServerSlot(const int32 position) const
	{
		return GetServerLootSlot(m_lootItems, position);
	}

	PacketParseResult LootClient::OnLootResponse(game::IncomingPacket& packet)
	{
		uint64 objectGuid;
		uint8 lootType;
		if (!(packet >> io::read<uint64>(objectGuid) >> io::read<uint8>(lootType)))
		{
			return PacketParseResult::Disconnect;
		}

		// Switch looted object
		if (objectGuid != m_requestedLootObject)
		{
			if (m_requestedLootObject != 0)
			{
				m_realmConnector.LootRelease(m_requestedLootObject);
			}
			m_requestedLootObject = objectGuid;
		}

		// Loot error?
		if (lootType == loot_type::None)
		{
			uint8 lootError;
			if (!(packet >> io::read<uint8>(lootError)))
			{
				return PacketParseResult::Disconnect;
			}

			DLOG("Failed to loot object " << log_hex_digit(objectGuid) << ": " << log_hex_digit(lootError));
			FrameManager::Get().TriggerLuaEvent("GAME_ERROR", GetLootErrorKey(lootError));
			return PacketParseResult::Pass;
		}

		// No loot error, so parse the actual loot
		uint8 itemCount;
		if (!(packet >> io::read<uint32>(m_lootMoney) >> io::read<uint8>(itemCount)))
		{
			return PacketParseResult::Disconnect;
		}

		// Build loot money string
		std::ostringstream strm;
		const int32 gold = ::floor(m_lootMoney / 10000);
		const int32 silver = ::floor(::fmod(m_lootMoney, 10000) / 100);
		const int32 copper = ::fmod(m_lootMoney, 100);
		if (gold > 0)
		{
			strm << gold << " ";
			
			if (const String* goldString = FrameManager::Get().GetLocalization().FindStringById("GOLD"))
			{
				strm << *goldString << " ";
			}
			else
			{
				strm << "GOLD ";
			}
		}
		if (silver > 0)
		{
			strm << silver << " ";

			if (const String* silverString = FrameManager::Get().GetLocalization().FindStringById("SILVER"))
			{
				strm << *silverString << " ";
			}
			else
			{
				strm << "SILVER ";
			}
		}
		if (copper > 0)
		{
			strm << copper << " ";

			if (const String* silverString = FrameManager::Get().GetLocalization().FindStringById("COPPER"))
			{
				strm << *silverString << " ";
			}
			else
			{
				strm << "COPPER ";
			}
		}

		m_lootMoneyString = strm.str();

		m_lootItems.clear();
		m_lootItems.reserve(12);

		for (uint8 i = 0; i < itemCount; ++i)
		{
			LootItem item;
			if (!(packet >> io::read<uint8>(item.slot) >> io::read<uint32>(item.itemId) >> io::read<uint32>(item.count) >> io::read<uint32>(item.displayId) >> io::skip<uint32>() >> io::skip<uint32>() >> io::read<uint8>(item.lootType)))
			{
				return PacketParseResult::Disconnect;
			}
			m_lootItems.emplace_back(std::move(item));

			m_itemInfoMissing++;
		}

		if (m_lootItems.empty())
		{
			FrameManager::Get().TriggerLuaEvent("LOOT_OPENED");
		}
		else
		{
			for (auto& item : m_lootItems)
			{
				m_itemCache.Get(item.itemId, [&](uint64 id, const ItemInfo& itemInfo)
					{
						for (auto& lootItem : m_lootItems)
						{
							if (lootItem.itemId == id)
							{
								lootItem.itemInfo = &itemInfo;
							}
						}

						if (m_itemInfoMissing == 1 && m_requestedLootObject != 0)
						{
							m_itemInfoMissing = 0;

							// Notify the loot frame manager
							FrameManager::Get().TriggerLuaEvent("LOOT_OPENED");
						}
						else
						{
							m_itemInfoMissing--;
						}
					});
			}
		}

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootReleaseResponse(game::IncomingPacket& packet)
	{
		m_lootMoney = 0;
		m_lootItems.clear();
		m_lootItems.reserve(12);
		m_requestedLootObject = 0;

		FrameManager::Get().TriggerLuaEvent("LOOT_CLOSED");

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootRemoved(game::IncomingPacket& packet)
	{
		uint8 slot;
		if (!(packet >> io::read<uint8>(slot)))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("Received SMSG_LOOT_REMOVED for slot " << static_cast<uint32>(slot));

		// Mark the item as looted in our local cache (keep it in the vector to maintain server sync)
		if (LootItem* item = GetLootItemByServerSlot(slot))
		{
			item->count = 0; // Mark as empty/looted
			item->itemInfo = nullptr; // Clear item info to indicate it's looted
		}

		// Calculate absolute slot (1-based for Lua, accounting for money slot)
		uint32 absoluteSlot = slot + 1;
		if (m_lootMoney > 0)
		{
			absoluteSlot += 1; // Account for money slot being first
		}

		// Trigger UI event to update the loot frame
		FrameManager::Get().TriggerLuaEvent("LOOT_SLOT_CLEARED", absoluteSlot);

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootMoneyNotify(game::IncomingPacket& packet)
	{
		uint32 receivedGold;
		if (!(packet >> io::read<uint32>(receivedGold)))
		{
			return PacketParseResult::Disconnect;
		}

		FrameManager::Get().TriggerLuaEvent("LOOT_MONEY_NOTIFY", static_cast<int32>(receivedGold));
		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootItemNotify(game::IncomingPacket& packet)
	{
		String memberName;
		uint32 itemId;
		uint8 quality;
		uint8 count;
		if (!(packet
			>> io::read_container<uint8>(memberName)
			>> io::read<uint32>(itemId)
			>> io::read<uint8>(quality)
			>> io::read<uint8>(count)))
		{
			return PacketParseResult::Disconnect;
		}

		DLOG("[LootItemNotify] Received: member=" << memberName << " item=" << itemId << " count=" << static_cast<uint32>(count));

		m_itemCache.Get(itemId, [memberName, itemId, quality, count](uint64, const ItemInfo& itemInfo)
		{
			FrameManager::Get().TriggerLuaEvent("MEMBER_LOOT_ITEM_RECEIVED",
				memberName,
				itemInfo.name,
				static_cast<int32>(itemId),
				static_cast<int32>(quality),
				static_cast<int32>(count));
		});

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootClearMoney(game::IncomingPacket& packet)
	{
		DLOG("Received SMSG_LOOT_CLEAR_MONEY");

		// Clear the money from our local state
		m_lootMoney = 0;
		m_lootMoneyString.clear();

		// Trigger UI event to update the loot frame - money slot is always slot 1 when present
		FrameManager::Get().TriggerLuaEvent("LOOT_SLOT_CLEARED", 1);

		// Everyone with a share in the money gets this packet, alone or in a party.
		FrameManager::Get().TriggerLuaEvent("LOOT_MONEY_CLEARED");

		return PacketParseResult::Pass;
	}

	void LootClient::LootObject(const GameObjectC& object)
	{
		// We request loot from the client
		m_requestedLootObject = object.GetGuid();
		m_realmConnector.Loot(m_requestedLootObject);
	}

	void LootClient::CloseLoot()
	{
		if (m_requestedLootObject == 0)
		{
			return;
		}

		m_realmConnector.LootRelease(m_requestedLootObject);
		m_requestedLootObject = 0;
	}

	void LootClient::AbortLoot()
	{
		if (m_requestedLootObject == 0)
		{
			return;
		}

		m_lootMoney = 0;
		m_lootItems.clear();
		m_requestedLootObject = 0;

		FrameManager::Get().TriggerLuaEvent("LOOT_CLOSED");
	}

	uint32 LootClient::GetNumLootSlots() const
	{
		uint32 count = static_cast<uint32>(m_lootItems.size());

		if (m_lootMoney > 0)
		{
			++count;
		}

		return count;
	}

	uint32 LootClient::GetNumLootItems() const
	{
		return static_cast<uint32>(m_lootItems.size());
	}

	bool LootClient::HasMoney() const
	{
		return m_lootMoney > 0;
	}

	void LootClient::SendLootRollByRollId(uint32 rollId, uint8 vote)
	{
		auto it = m_activeRolls.find(rollId);
		if (it == m_activeRolls.end())
		{
			return;
		}

		const uint64 lootGuid = it->second.lootGuid;
		const uint8 slot = it->second.slot;

		m_realmConnector.sendSinglePacket([lootGuid, slot, vote](game::OutgoingPacket& packet)
		{
			packet.Start(game::client_realm_packet::LootRoll);
			packet
				<< io::write<uint64>(lootGuid)
				<< io::write<uint8>(slot)
				<< io::write<uint8>(vote);
			packet.Finish();
		});
	}

	PacketParseResult LootClient::OnStartLootRoll(game::IncomingPacket& packet)
	{
		uint64 lootGuid = 0;
		uint8 slot = 0;
		uint32 itemId = 0;
		uint32 rollTime = 0;
		if (!(packet >> io::read<uint64>(lootGuid) >> io::read<uint8>(slot) >> io::read<uint32>(itemId) >> io::read<uint32>(rollTime)))
		{
			return PacketParseResult::Disconnect;
		}

		const uint32 rollId = m_nextRollId++;
		m_activeRolls[rollId] = { lootGuid, slot };

		m_itemCache.Get(itemId, [rollId, itemId, rollTime](uint64, const ItemInfo& itemInfo)
		{
			FrameManager::Get().TriggerLuaEvent(
				"START_LOOT_ROLL",
				static_cast<uint32>(rollId),
				static_cast<uint32>(itemId),
				static_cast<uint32>(rollTime),
				itemInfo.name,
				static_cast<uint32>(itemInfo.quality),
				static_cast<uint32>(itemInfo.displayId));
		});

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootRollWon(game::IncomingPacket& packet)
	{
		uint64 lootGuid = 0;
		uint8 slot = 0;
		uint32 itemId = 0;
		uint64 winnerGuid = 0;
		uint8 winningRoll = 0;
		uint8 winningVote = 0;
		String winnerName;
		if (!(packet >> io::read<uint64>(lootGuid) >> io::read<uint8>(slot) >> io::read<uint32>(itemId) >> io::read<uint64>(winnerGuid) >> io::read<uint8>(winningRoll) >> io::read<uint8>(winningVote) >> io::read_container<uint8>(winnerName)))
		{
			return PacketParseResult::Disconnect;
		}

		// Find and remove the matching roll
		uint32 rollId = 0;
		for (auto it = m_activeRolls.begin(); it != m_activeRolls.end(); ++it)
		{
			if (it->second.lootGuid == lootGuid && it->second.slot == slot)
			{
				rollId = it->first;
				m_activeRolls.erase(it);
				break;
			}
		}

		m_itemCache.Get(itemId, [rollId, itemId, winningRoll, winningVote, winnerName](uint64, const ItemInfo& itemInfo)
		{
			FrameManager::Get().TriggerLuaEvent(
				"LOOT_ROLL_WON",
				static_cast<uint32>(rollId),
				static_cast<uint32>(itemId),
				static_cast<uint32>(winningRoll),
				static_cast<uint32>(winningVote),
				itemInfo.name,
				static_cast<uint32>(itemInfo.quality),
				winnerName);
		});

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootAllPassed(game::IncomingPacket& packet)
	{
		uint64 lootGuid = 0;
		uint8 slot = 0;
		uint32 itemId = 0;
		if (!(packet >> io::read<uint64>(lootGuid) >> io::read<uint8>(slot) >> io::read<uint32>(itemId)))
		{
			return PacketParseResult::Disconnect;
		}

		// Find and remove the matching roll
		uint32 rollId = 0;
		for (auto it = m_activeRolls.begin(); it != m_activeRolls.end(); ++it)
		{
			if (it->second.lootGuid == lootGuid && it->second.slot == slot)
			{
				rollId = it->first;
				m_activeRolls.erase(it);
				break;
			}
		}

		// If loot window is open for this object, mark the item as free-for-all
		if (m_requestedLootObject == lootGuid)
		{
			for (auto& lootItem : m_lootItems)
			{
				if (lootItem.slot == slot)
				{
					lootItem.lootType = loot_slot_type::AllowLoot;
					break;
				}
			}
		}

		FrameManager::Get().TriggerLuaEvent(
			"LOOT_ROLL_ALL_PASSED",
			static_cast<uint32>(rollId),
			static_cast<uint32>(itemId));

		return PacketParseResult::Pass;
	}

	PacketParseResult LootClient::OnLootRollResult(game::IncomingPacket& packet)
	{
		uint64 lootGuid = 0;
		uint8 slot = 0;
		uint32 itemId = 0;
		uint64 playerGuid = 0;
		uint8 vote = 0;
		uint8 rollValue = 0;
		String playerName;
		if (!(packet >> io::read<uint64>(lootGuid) >> io::read<uint8>(slot) >> io::read<uint32>(itemId) >> io::read<uint64>(playerGuid) >> io::read<uint8>(vote) >> io::read<uint8>(rollValue) >> io::read_container<uint8>(playerName)))
		{
			return PacketParseResult::Disconnect;
		}

		m_itemCache.Get(itemId, [vote, rollValue, playerName](uint64, const ItemInfo& itemInfo)
		{
			FrameManager::Get().TriggerLuaEvent(
				"LOOT_ROLL_RESULT",
				static_cast<uint32>(vote),
				static_cast<uint32>(rollValue),
				playerName,
				itemInfo.name,
				static_cast<uint32>(itemInfo.quality),
				static_cast<uint32>(itemInfo.id));
		});

		return PacketParseResult::Pass;
	}
}

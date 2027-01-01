#pragma once

#include "connection.h"
#include "data/db_cache.h"
#include "base/typedefs.h"
#include "base/signal.h"
#include "game/item.h"
#include "game_protocol/game_incoming_packet.h"
#include "net/realm_connector.h"
#include "loot_window_item.h"

namespace mmo
{
	class GameObjectC;

	class LootClient final
	{
	public:
		LootClient(RealmConnector& connector, DBCache<ItemInfo, game::client_realm_packet::ItemQuery>& itemCache)
			: m_realmConnector(connector)
			, m_itemCache(itemCache)
		{
		}
		~LootClient() = default;

		using LootItem = LootWindowItem;

	public:
		void Initialize();

		void Shutdown();

	public:
		bool IsLooting() const { return m_requestedLootObject != 0; }

		uint64 GetLootedObjectGuid() const { return m_requestedLootObject; }

		void LootObject(const GameObjectC& object);

		void CloseLoot();

		/// Forgets the loot without telling the server, as the looted object is out of reach.
		void AbortLoot();

		uint32 GetNumLootSlots() const;

		uint32 GetNumLootItems() const;

		bool HasMoney() const;

		const String& GetLootMoneyString() const { return m_lootMoneyString; }

		/// Gets an item by its position in the received list, which is not its server slot.
		LootItem* GetLootItem(uint32 index);

		/// Gets an item by the server's loot slot, nullptr if the slot is not part of the open loot.
		LootItem* GetLootItemByServerSlot(uint32 serverSlot);

		/// Gets the server's loot slot of the item at a 1-based position among the items which are still
		/// there (money not counted), -1 if there is none.
		int32 GetServerSlot(int32 position) const;

		/// Sends a loot-roll vote to the server using a roll ID.
		/// @param rollId The roll ID (maps to the stored lootGuid + slot internally).
		/// @param vote The vote type (0=Pass, 1=Need, 2=Greed).
		void SendLootRollByRollId(uint32 rollId, uint8 vote);

		/// Asks the server to hand a master loot item of the open loot to a party member (loot master only).
		/// @param slot The server-side loot slot.
		/// @param targetGuid The character guid of the receiving party member.
		void SendMasterLootItem(uint8 slot, uint64 targetGuid);

		/// Gets the localization key of the game error shown for a loot_error value.
		static const char* GetLootErrorKey(uint8 lootError);

		/// Returns a reference to the item cache.
		DBCache<ItemInfo, game::client_realm_packet::ItemQuery>& GetItemCache() { return m_itemCache; }

	private:
		PacketParseResult OnLootResponse(game::IncomingPacket& packet);

		PacketParseResult OnLootReleaseResponse(game::IncomingPacket& packet);

		PacketParseResult OnLootRemoved(game::IncomingPacket& packet);

		PacketParseResult OnLootMoneyNotify(game::IncomingPacket& packet);

		PacketParseResult OnLootItemNotify(game::IncomingPacket& packet);

		PacketParseResult OnLootClearMoney(game::IncomingPacket& packet);

		PacketParseResult OnStartLootRoll(game::IncomingPacket& packet);

		PacketParseResult OnLootRollWon(game::IncomingPacket& packet);

		PacketParseResult OnLootAllPassed(game::IncomingPacket& packet);

		PacketParseResult OnLootRollResult(game::IncomingPacket& packet);

		PacketParseResult OnMasterLootResult(game::IncomingPacket& packet);

	private:
		RealmConnector& m_realmConnector;
		DBCache<ItemInfo, game::client_realm_packet::ItemQuery>& m_itemCache;
		uint64 m_requestedLootObject = 0;
		RealmConnector::PacketHandlerHandleContainer m_packetHandlerConnections;

		uint32 m_lootMoney = 0;
		std::vector<LootItem> m_lootItems;
		String m_lootMoneyString;
		uint32 m_itemInfoMissing = 0;

		/// Data for an active loot roll (stores the GUID safely in C++).
		struct RollData
		{
			uint64 lootGuid;
			uint8 slot;
		};

		/// Maps roll IDs to their data.
		std::map<uint32, RollData> m_activeRolls;

		/// Next roll ID counter.
		uint32 m_nextRollId = 1;
	};
}

#pragma once

#include "data/db_cache.h"
#include "base/non_copyable.h"
#include "game/item.h"
#include "net/realm_connector.h"

struct lua_State;

namespace mmo
{
	class VendorClient final : public NonCopyable
	{
	public:

		struct VendorItemEntry
		{
			uint32 index;
			uint32 itemId;
			uint32 displayId;
			uint32 maxCount;
			uint32 buyPrice;
			uint32 durability;
			uint32 buyCount;
			uint32 extendedCost;
			const ItemInfo* itemData = nullptr;
		};

		/// One item the player sold to a vendor during this session and can buy back again.
		struct VendorBuyBackEntry
		{
			uint32 slot;
			uint32 itemId;
			uint32 displayId;
			uint32 stackCount;
			uint32 price;
			uint32 durability;
			const ItemInfo* itemData = nullptr;
		};

	public:
		VendorClient(RealmConnector& connector, DBCache<ItemInfo, game::client_realm_packet::ItemQuery>& itemCache);
		~VendorClient();

	public:
		void Initialize();

		void Shutdown();

		void RegisterScriptFunctions(lua_State* lua);

	public:
		bool HasVendor() const { return m_vendorGuid != 0; }

		uint64 GetVendorGuid() const { return m_vendorGuid; }

		void SellItem(uint64 itemGuid) const;

		void BuyItem(uint32 index, uint8 count) const;

		/// Asks the server to buy back the item at the given index of the buyback list.
		void BuyBackItem(uint32 index) const;

		void CloseVendor();

		uint32 GetNumVendorItems() const;

		const std::vector<VendorItemEntry>& GetVendorItems() const { return m_vendorItems; }

		uint32 GetNumBuyBackItems() const;

		const std::vector<VendorBuyBackEntry>& GetBuyBackItems() const { return m_buyBackItems; }

	private:
		PacketParseResult OnListInventory(game::IncomingPacket& packet);

		PacketParseResult OnBuyBackList(game::IncomingPacket& packet);

		/// Counts one resolved item info of the current vendor list and shows the vendor once all are known.
		void OnVendorItemResolved();

	private:
		RealmConnector& m_realmConnector;
		DBCache<ItemInfo, game::client_realm_packet::ItemQuery>& m_itemCache;
		RealmConnector::PacketHandlerHandleContainer m_packetHandlerConnections;

		std::vector<VendorItemEntry> m_vendorItems;
		std::vector<VendorBuyBackEntry> m_buyBackItems;
		/// Item infos of the current vendor list still being fetched; VENDOR_SHOW fires when it reaches 0.
		uint32 m_vendorPendingRequestCount = 0;
		/// Bumped for every vendor list, so item info answers for an older list are ignored.
		uint32 m_vendorListGeneration = 0;
		uint64 m_vendorGuid = 0;
	};
}

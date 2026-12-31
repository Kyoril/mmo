// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "game/bag_slots.h"
#include "net/realm_connector.h"

#include <array>
#include <optional>

struct lua_State;

namespace mmo
{
	/// Client side of buying additional bag slots and realm bag slots.
	class BagSlotClient final : public NonCopyable
	{
	public:
		/// Creates the system.
		/// @param connector Connection used to send the purchases.
		explicit BagSlotClient(RealmConnector& connector);
		~BagSlotClient() override;

	public:
		/// Starts to listen for answers and forgets what the server confirmed to the previous character.
		void Initialize();

		/// Stops to listen for answers.
		void Shutdown();

		/// Registers the functions and constants for the UI scripts.
		void RegisterScriptFunctions(lua_State* lua);

	public:
		/// Asks the server for the next slot of a kind. The answer comes as an event.
		void BuyBagSlot(bag_slot_kind::Type kind) const;

		/// Gets how many slots of a kind are bought. The slots every character has are not counted.
		[[nodiscard]] uint8 GetBoughtSlotCount(bag_slot_kind::Type kind) const;

		/// Gets the price of the next slot of a kind in copper, or 0 if all are bought.
		[[nodiscard]] uint32 GetNextSlotPrice(bag_slot_kind::Type kind) const;

		/// Whether looted items go into the realm bags first.
		[[nodiscard]] bool IsLootToRealmBags() const;

		/// Chooses whether looted items go into the realm bags first. Does nothing without a realm bag slot.
		void SetLootToRealmBags(bool enabled);

	private:
		PacketParseResult OnBuyBagSlotResult(game::IncomingPacket& packet);

	private:
		RealmConnector& m_realmConnector;
		RealmConnector::PacketHandlerHandleContainer m_packetHandlerConnections;

		/// The numbers of slots by kind as the server confirmed them last. The answer to a purchase can arrive
		/// before the player field changes. Slots are never lost, so the higher number is the newer one.
		std::array<uint8, bag_slot_kind::Count_> m_confirmedCounts{};

		/// What the player chose since entering the world. The player field follows a moment later.
		std::optional<bool> m_chosenLootToRealmBags;
	};
}

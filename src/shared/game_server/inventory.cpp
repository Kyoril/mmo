// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "inventory.h"

#include "game/bag_slots.h"
#include "game/inventory_fields.h"

#include "game_server/objects/game_bag_s.h"
#include "game_server/objects/game_item_s.h"
#include "game_server/objects/game_player_s.h"
#include "inventory_repository.h"
#include "inventory_sort_plan.h"
#include "base/linear_set.h"
#include "base/utilities.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "log/default_log_levels.h"
#include "proto_data/project.h"
#include "shared/proto_data/items.pb.h"

#include <algorithm>

namespace mmo
{

	io::Writer &operator<<(io::Writer &w, ItemData const &object)
	{
		w.WritePOD(object);
		return w;
	}

	io::Reader &operator>>(io::Reader &r, ItemData &object)
	{
		r.readPOD(object);
		return r;
	}

	Inventory::Inventory(GamePlayerS &owner)
		: m_owner(owner), m_nextBuyBackSlot(player_buy_back_slots::Start), m_repository(nullptr), m_isDirty(false), m_validator(std::make_unique<ItemValidator>(owner, owner.GetProject())), m_slotManager(std::make_unique<SlotManager>(*this)), m_commandFactory(std::make_unique<InventoryCommandFactory>(*this, *this, *this, *this)), m_commandLogger(std::make_unique<InventoryCommandLogger>()), m_itemFactory(std::make_unique<ItemFactory>(*this)), m_equipmentManager(std::make_unique<EquipmentManager>(*this)), m_bagManager(std::make_unique<BagManager>(*this))
	{
		// Connect to item change signals to automatically mark inventory as dirty
		m_inventoryConnections += itemInstanceCreated.connect([this](std::shared_ptr<GameItemS>, uint16)
															  { MarkDirty(); });

		m_inventoryConnections += itemInstanceUpdated.connect([this](std::shared_ptr<GameItemS>, uint16)
															  { MarkDirty(); });

		m_inventoryConnections += itemInstanceDestroyed.connect([this](std::shared_ptr<GameItemS>, uint16)
																{ MarkDirty(); });
	}

	InventoryChangeFailure Inventory::ValidateCarryLimit(const proto::ItemEntry &entry, const uint16 amount) const
	{
		if (entry.maxcount() > 0 && static_cast<uint32>(GetItemCount(entry.id()) + amount) > entry.maxcount())
		{
			return inventory_change_failure::CantCarryMoreOfThis;
		}

		return inventory_change_failure::Okay;
	}

	// Helper method to validate item count limits
	InventoryChangeFailure Inventory::ValidateItemLimits(const proto::ItemEntry &entry, uint16 amount) const
	{
		if (const auto result = ValidateCarryLimit(entry, amount); result != inventory_change_failure::Okay)
		{
			return result;
		}

		const uint16 itemCount = GetItemCount(entry.id());

		// Quick check if there are enough free slots (only works if we don't have an item of this type yet)
		const uint16 requiredSlots = (amount - 1) / entry.maxstack() + 1;
		if ((itemCount == 0 || entry.maxstack() <= 1) && requiredSlots > GetFreeSlotCount())
		{
			return inventory_change_failure::InventoryFull;
		}

		return inventory_change_failure::Okay;
	}

	// Helper method to find available slots for item creation
	InventoryChangeFailure Inventory::FindAvailableSlots(const proto::ItemEntry &entry, uint16 amount, ItemSlotInfo &slotInfo) const
	{
		// Delegate to SlotManager service which has the same logic
		SlotAllocationResult result;
		auto validationResult = m_slotManager->FindAvailableSlots(entry, amount, result);

		if (validationResult.IsFailure())
		{
			return validationResult.GetError();
		}

		// Copy results to legacy structure
		slotInfo.emptySlots = result.emptySlots;
		slotInfo.usedCapableSlots = result.usedCapableSlots;
		slotInfo.availableStacks = result.availableStacks;

		return inventory_change_failure::Okay;
	}

	// Helper method to add items to existing stacks
	uint16 Inventory::AddToExistingStacks(const proto::ItemEntry &entry, uint16 amount, const LinearSet<uint16> &usedCapableSlots, std::map<uint16, uint16> *out_addedBySlot)
	{
		uint16 amountLeft = amount;

		for (const auto &slot : usedCapableSlots)
		{
			auto item = m_itemsBySlot[slot];
			const uint16 added = item->AddStacks(amountLeft);
			amountLeft -= added;

			if (added > 0)
			{
				UpdateItemStack(entry, item, slot, added, out_addedBySlot);
			}

			if (amountLeft == 0)
			{
				break;
			}
		}

		return amountLeft;
	}

	// Helper method to update item stack and notify systems
	void Inventory::UpdateItemStack(const proto::ItemEntry &entry, std::shared_ptr<GameItemS> item, uint16 slot, uint16 added, std::map<uint16, uint16> *out_addedBySlot)
	{
		m_itemCounter[entry.id()] += added;

		if (out_addedBySlot)
		{
			out_addedBySlot->insert(std::make_pair(slot, added));
		}

		itemInstanceUpdated(item, slot);
		NotifySlotUpdate(slot);
	}

	// Helper method to notify about slot updates
	void Inventory::NotifySlotUpdate(uint16 slot)
	{
		const InventorySlot invSlot = InventorySlot::FromAbsolute(slot);
		
		if (invSlot.IsInventory() || invSlot.IsEquipment() || invSlot.IsBagPack() || invSlot.IsBankItem() || invSlot.IsBankBag() || invSlot.IsRealmBag())
		{
			m_owner.Invalidate(GetInventorySlotField(static_cast<uint8>(slot & 0xFF)));
			m_owner.Invalidate(GetInventorySlotField(static_cast<uint8>(slot & 0xFF)) + 1);
		}
		else if (invSlot.IsBag() || invSlot.IsBankBagContent() || invSlot.IsRealmBagContent())
		{
			auto bag = GetBagAtSlot(slot);
			if (bag)
			{
				bag->Invalidate(object_fields::Slot_1 + (slot & 0xFF) * 2);
				bag->Invalidate(object_fields::Slot_1 + (slot & 0xFF) * 2 + 1);
				itemInstanceUpdated(bag, slot);
			}
		}
	}

	// Helper method to create new item instances
	uint16 Inventory::CreateNewItems(const proto::ItemEntry &entry, uint16 amount, const LinearSet<uint16> &emptySlots, std::map<uint16, uint16> *out_addedBySlot)
	{
		uint16 amountLeft = amount;

		for (const auto &slot : emptySlots)
		{
			// Use ItemFactory to create item with proper initialization
			const uint16 stacksToCreate = std::min(amountLeft, static_cast<uint16>(entry.maxstack()));
			auto item = m_itemFactory->CreateItem(entry, InventorySlot::FromAbsolute(slot), stacksToCreate);
			if (!item)
			{
				continue;
			}

			amountLeft -= stacksToCreate;

			// Update counters and tracking
			m_itemCounter[entry.id()] += stacksToCreate;

			if (out_addedBySlot)
			{
				out_addedBySlot->insert(std::make_pair(slot, stacksToCreate));
			}

			// Add to inventory
			AddItemToSlot(item, slot);

			if (amountLeft == 0)
			{
				break;
			}
		}

		return amountLeft;
	}

	// Helper method to create a single item instance
	std::shared_ptr<GameItemS> Inventory::CreateSingleItem(const proto::ItemEntry &entry, uint16 slot)
	{
		// Delegate to ItemFactory service
		return m_itemFactory->CreateItem(entry, InventorySlot::FromAbsolute(slot), 1);
	}

	// Helper method to add an item to a specific slot and update all related systems
	void Inventory::AddItemToSlot(std::shared_ptr<GameItemS> item, uint16 slot)
	{
		// Add to slot map
		m_itemsBySlot[slot] = item;

		// Setup despawn signal watching
		m_itemDespawnSignals[item->GetGuid()] = item->despawned.connect(
			std::bind(&Inventory::OnItemDespawned, this, std::placeholders::_1));

		// Notify about item creation
		itemInstanceCreated(item, slot);

		// Update player fields based on slot type
		UpdatePlayerFieldsForNewItem(item, slot);
	}

	// Helper method to update player fields when adding a new item
	void Inventory::UpdatePlayerFieldsForNewItem(std::shared_ptr<GameItemS> item, uint16 slot)
	{
		const InventorySlot invSlot = InventorySlot::FromAbsolute(slot);
		const uint8 bag = invSlot.GetBag();
		const uint8 subslot = invSlot.GetSlot();

		if (bag == player_inventory_slots::Bag_0)
		{
			m_owner.Set<uint64>(GetInventorySlotField(subslot), item->GetGuid());

			if (invSlot.IsBagPack())
			{
				m_owner.ApplyItemStats(*item, true);
			}

			if (invSlot.IsEquipment())
			{
				UpdateEquipmentVisuals(item, subslot);
				m_owner.ApplyItemStats(*item, true);
			}
		}
		else if (invSlot.IsBag() || invSlot.IsBankBagContent() || invSlot.IsRealmBagContent())
		{
			UpdateBagSlot(item, bag, subslot);
		}
	}

	// Helper method to update equipment visuals
	void Inventory::UpdateEquipmentVisuals(std::shared_ptr<GameItemS> item, uint8 subslot)
	{
		// Delegate to context implementation which handles the actual update
		UpdateEquipmentVisual(subslot, item->GetEntry().id(), item->Get<uint64>(object_fields::Creator));
	}

	// Helper method to update bag slot
	void Inventory::UpdateBagSlot(std::shared_ptr<GameItemS> item, uint8 bag, uint8 subslot)
	{
		// Delegate to BagManager service
		m_bagManager->UpdateBagSlot(item, bag, subslot);
	}

	InventoryChangeFailure Inventory::CreateItems(const proto::ItemEntry &entry, uint16 amount /* = 1*/, std::map<uint16, uint16> *out_addedBySlot /* = nullptr*/)
	{
		if (amount == 0)
		{
			amount = 1;
		}

		// Validate item count limits
		if (auto result = ValidateItemLimits(entry, amount); result != inventory_change_failure::Okay)
		{
			return result;
		}

		// Find available slots for items
		ItemSlotInfo slotInfo;
		if (auto result = FindAvailableSlots(entry, amount, slotInfo); result != inventory_change_failure::Okay)
		{
			return result;
		}

		if (auto result = PlaceItems(entry, amount, slotInfo, out_addedBySlot); result != inventory_change_failure::Okay)
		{
			return result;
		}

		// Quest check
		m_owner.OnQuestItemAddedCredit(entry, amount);
		return inventory_change_failure::Okay;
	}

	InventoryChangeFailure Inventory::AddLoot(const proto::ItemEntry &entry, const uint16 amount /* = 1*/, std::map<uint16, uint16> *out_addedBySlot /* = nullptr*/)
	{
		if (amount == 0 || !m_owner.IsLootToRealmBags() || !IsLootedIntoRealmBags(entry.flags(), entry.bonding(), entry.itemclass()))
		{
			return CreateItems(entry, amount, out_addedBySlot);
		}

		SlotAllocationResult realmSlots;
		const uint16 realmAmount = m_slotManager->FindRealmBagSlots(entry, amount, realmSlots);
		if (realmAmount == 0)
		{
			return CreateItems(entry, amount, out_addedBySlot);
		}

		if (const auto result = ValidateCarryLimit(entry, amount); result != inventory_change_failure::Okay)
		{
			return result;
		}

		// Look for room for the rest before anything is placed
		const uint16 ownAmount = amount - realmAmount;
		ItemSlotInfo ownSlots;
		if (ownAmount > 0)
		{
			if (const auto result = FindAvailableSlots(entry, ownAmount, ownSlots); result != inventory_change_failure::Okay)
			{
				return result;
			}
		}

		ItemSlotInfo realmSlotInfo;
		realmSlotInfo.emptySlots = realmSlots.emptySlots;
		realmSlotInfo.usedCapableSlots = realmSlots.usedCapableSlots;
		realmSlotInfo.availableStacks = realmSlots.availableStacks;
		if (const auto result = PlaceItems(entry, realmAmount, realmSlotInfo, out_addedBySlot); result != inventory_change_failure::Okay)
		{
			return result;
		}

		if (ownAmount > 0)
		{
			if (const auto result = PlaceItems(entry, ownAmount, ownSlots, out_addedBySlot); result != inventory_change_failure::Okay)
			{
				return result;
			}
		}

		// Quest check
		m_owner.OnQuestItemAddedCredit(entry, amount);
		return inventory_change_failure::Okay;
	}

	InventoryChangeFailure Inventory::PlaceItems(const proto::ItemEntry &entry, const uint16 amount, const ItemSlotInfo &slotInfo, std::map<uint16, uint16> *out_addedBySlot)
	{
		// Add items to existing stacks first
		uint16 amountLeft = AddToExistingStacks(entry, amount, slotInfo.usedCapableSlots, out_addedBySlot);

		// Create new items for remaining amount
		if (amountLeft > 0)
		{
			amountLeft = CreateNewItems(entry, amountLeft, slotInfo.emptySlots, out_addedBySlot);
		}

		// Validate that all items were created successfully
		if (amountLeft > 0)
		{
			ELOG("Could not add all items, something went really wrong! " << __FUNCTION__);
			return inventory_change_failure::InventoryFull;
		}

		return inventory_change_failure::Okay;
	}

	// Helper method to find an empty slot
	uint16 Inventory::FindEmptySlot() const
	{
		// Delegate to SlotManager service
		return m_slotManager->FindFirstEmptySlot();
	}

	std::vector<uint16> Inventory::GetRemovableSlots(const uint32 itemId) const
	{
		std::vector<uint16> slots;

		// What the character carries goes first
		ForEachBag([this, itemId, &slots](const uint8 bag, const uint8 slotStart, const uint8 slotEnd) -> bool
		{
			for (uint8 slot = slotStart; slot < slotEnd; ++slot)
			{
				const uint16 absoluteSlot = InventorySlot::FromRelative(bag, slot).GetAbsolute();
				const auto it = m_itemsBySlot.find(absoluteSlot);
				if (it != m_itemsBySlot.end() && it->second->GetEntry().id() == itemId)
				{
					slots.push_back(absoluteSlot);
				}
			}

			return true;
		});

		// Then the realm bags, then the bank, and what is worn last. All of these are part of GetItemCount.
		std::vector<uint16> bankSlots;
		std::vector<uint16> wornSlots;
		for (const auto& [absoluteSlot, item] : m_itemsBySlot)
		{
			const InventorySlot slot = InventorySlot::FromAbsolute(absoluteSlot);
			if (item->GetEntry().id() != itemId || slot.IsBuyBack() || slot.IsCarried())
			{
				continue;
			}

			// A bag that still holds something must not vanish with its content
			if (item->GetTypeId() == ObjectTypeId::Container && !static_cast<const GameBagS&>(*item).IsEmpty())
			{
				continue;
			}

			if (slot.IsRealmBagContent())
			{
				slots.push_back(absoluteSlot);
			}
			else if (slot.IsEquipment() || slot.IsBagPack() || slot.IsRealmBag())
			{
				wornSlots.push_back(absoluteSlot);
			}
			else
			{
				bankSlots.push_back(absoluteSlot);
			}
		}

		slots.insert(slots.end(), bankSlots.begin(), bankSlots.end());
		slots.insert(slots.end(), wornSlots.begin(), wornSlots.end());
		return slots;
	}

	InventoryChangeFailure Inventory::RemoveItems(const proto::ItemEntry &entry, uint16 amount)
	{
		// We don't have enough items, so we don't need to bother iterating through
		const uint16 itemCount = GetItemCount(entry.id());
		if (itemCount < amount)
		{
			// Maybe use a different result
			return inventory_change_failure::ItemNotFound;
		}

		if (itemCount == 0)
		{
			return inventory_change_failure::Okay;
		}

		const std::vector<uint16> slots = GetRemovableSlots(entry.id());

		uint32 removable = 0;
		for (const uint16 slot : slots)
		{
			removable += m_itemsBySlot.at(slot)->GetStackCount();
		}

		// Nothing is taken unless everything can be taken, so that nobody pays only a part of a price
		if (removable < amount)
		{
			return inventory_change_failure::ItemNotFound;
		}

		// If amount equals 0, remove ALL items of that entry.
		uint32 itemsToDelete = amount == 0 ? removable : amount;
		for (const uint16 slot : slots)
		{
			if (itemsToDelete == 0)
			{
				break;
			}

			const auto item = m_itemsBySlot.at(slot);
			const uint32 stackCount = item->GetStackCount();
			if (stackCount <= itemsToDelete)
			{
				// Remove item at this slot
				if (const auto result = RemoveItem(slot); result != inventory_change_failure::Okay)
				{
					ELOG("Could not remove item at slot " << slot);
				}
				else
				{
					itemsToDelete -= stackCount;
				}
			}
			else
			{
				// Reduce stack count
				item->Set<uint32>(object_fields::StackCount, stackCount - itemsToDelete);
				m_itemCounter[entry.id()] -= itemsToDelete;
				itemsToDelete = 0;

				// Notify client about this update
				itemInstanceUpdated(item, slot);
			}
		}

		return inventory_change_failure::Okay;
	}

	// Helper method to cleanup equipment when removing an item
	void Inventory::CleanupRemovedEquipment(std::shared_ptr<GameItemS> item, uint16 absoluteSlot)
	{
		const InventorySlot invSlot = InventorySlot::FromAbsolute(absoluteSlot);
		const uint8 bag = invSlot.GetBag();
		const uint8 subslot = invSlot.GetSlot();

		if (bag == player_inventory_slots::Bag_0)
		{
			m_owner.Set<uint64>(GetInventorySlotField(subslot), 0);
			
			if (invSlot.IsBagPack())
			{
				m_owner.ApplyItemStats(*item, false);
			}

			if (invSlot.IsEquipment())
			{
				m_owner.Set<uint32>(GetVisibleItemField(subslot), 0);
				m_owner.Set<uint64>(GetVisibleItemCreatorField(subslot), 0);
				m_owner.ApplyItemStats(*item, false);
			}
		}
		else if (invSlot.IsBag() || invSlot.IsBankBagContent() || invSlot.IsRealmBagContent())
		{
			auto packSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, bag).GetAbsolute();
			auto bagInst = GetBagAtSlot(packSlot);
			if (bagInst)
			{
				bagInst->Set<uint64>(object_fields::Slot_1 + (subslot * 2), 0);
				itemInstanceUpdated(bagInst, packSlot);
			}
		}
	}

	// Helper method to find or create a buyback slot
	uint16 Inventory::FindOrCreateBuybackSlot()
	{
		uint16 oldestFieldSlot = 0;
		uint16 slot = player_buy_back_slots::Start;
		uint32 oldestSlotTime = std::numeric_limits<uint32>::max();

		do
		{
			const uint16 fieldSlot = slot - player_buy_back_slots::Start;
			const uint64 buyBackGuid = m_owner.Get<uint64>(object_fields::VendorBuybackSlot_1 + (fieldSlot * 2));
			if (buyBackGuid == 0)
			{
				return slot; // Found a free slot
			}

			const uint32 slotTime = m_owner.Get<uint32>(object_fields::BuybackTimestamp_1 + fieldSlot);
			if (slotTime < oldestSlotTime)
			{
				oldestSlotTime = slotTime;
				oldestFieldSlot = slot;
			}
		} while (++slot < player_buy_back_slots::End);

		// No free slot available, discard the oldest one. The item instance was already despawned
		// for the client when it was sold, so it is only dropped here.
		m_itemsBySlot.erase(oldestFieldSlot);

		return oldestFieldSlot;
	}

	std::shared_ptr<GameItemS> Inventory::GetBuyBackItem(const uint8 buyBackSlot) const
	{
		if (buyBackSlot >= player_buy_back_slots::Count_)
		{
			return nullptr;
		}

		const auto it = m_itemsBySlot.find(static_cast<uint16>(player_buy_back_slots::Start + buyBackSlot));
		if (it == m_itemsBySlot.end())
		{
			return nullptr;
		}

		return it->second;
	}

	uint32 Inventory::GetBuyBackPrice(const uint8 buyBackSlot) const
	{
		if (buyBackSlot >= player_buy_back_slots::Count_)
		{
			return 0;
		}

		return m_owner.Get<uint32>(object_fields::BuybackPrice_1 + buyBackSlot);
	}

	InventoryChangeFailure Inventory::BuyBackItem(const uint8 buyBackSlot)
	{
		const auto item = GetBuyBackItem(buyBackSlot);
		if (!item)
		{
			return inventory_change_failure::ItemNotFound;
		}

		// The whole item instance is handed back, so it needs a free slot of its own.
		const uint16 targetSlot = FindEmptySlot();
		if (targetSlot == 0)
		{
			return inventory_change_failure::InventoryFull;
		}

		// Release the buyback slot before the item is handed back
		m_itemsBySlot.erase(static_cast<uint16>(player_buy_back_slots::Start + buyBackSlot));
		m_owner.Set<uint64>(object_fields::VendorBuybackSlot_1 + (buyBackSlot * 2), 0);
		m_owner.Set<uint32>(object_fields::BuybackPrice_1 + buyBackSlot, 0);
		m_owner.Set<uint32>(object_fields::BuybackTimestamp_1 + buyBackSlot, 0);

		const uint16 stacks = static_cast<uint16>(item->GetStackCount());
		m_itemCounter[item->GetEntry().id()] += stacks;

		AddItemToSlot(item, targetSlot);

		// Quest check
		m_owner.OnQuestItemAddedCredit(item->GetEntry(), stacks);

		return inventory_change_failure::Okay;
	}

	InventoryChangeFailure Inventory::RemoveItem(uint16 absoluteSlot, uint16 stacks /* = 0*/, bool sold /* = false*/)
	{
		// Try to find item
		auto it = m_itemsBySlot.find(absoluteSlot);
		if (it == m_itemsBySlot.end())
		{
			return inventory_change_failure::ItemNotFound;
		}

		// Updated cached item counter
		const uint32 stackCount = it->second->GetStackCount();
		bool removedCompletely = false;
		if (stacks == 0 || stacks > stackCount)
		{
			stacks = stackCount;
		}
		m_itemCounter[it->second->GetEntry().id()] -= stacks;

		// Increase ref count since the item instance might be destroyed below
		auto item = it->second;
		if (stackCount == stacks)
		{
			removedCompletely = true;

			// No longer watch for item despawn
			m_itemDespawnSignals.erase(item->GetGuid());

			// Remove item from slot
			m_itemsBySlot.erase(it);

			// Cleanup equipment/bag effects
			CleanupRemovedEquipment(item, absoluteSlot);

			// The item leaves the owner's inventory either way: a sold item only lives on in a
			// buyback slot on the server, so the client has to drop its object in both cases.
			itemInstanceDestroyed(item, absoluteSlot);
		}
		else
		{
			item->Set<uint32>(object_fields::StackCount, stackCount - stacks);
			itemInstanceUpdated(it->second, absoluteSlot);
		}
		
		// Handle sold items (buyback logic). Only a completely removed stack may enter a buyback
		// slot: a partially sold stack keeps its item instance in the inventory, so storing the
		// very same instance in a buyback slot as well would hand it out twice.
		if (sold && removedCompletely)
		{
			const uint16 slot = FindOrCreateBuybackSlot();
			const uint32 slotTime = ::time(nullptr);
			const uint16 fieldSlot = slot - player_buy_back_slots::Start;

			// Save in buyback slot
			m_itemsBySlot[slot] = item;

			// Update buyback fields
			m_owner.Set<uint64>(object_fields::VendorBuybackSlot_1 + (fieldSlot * 2), item->GetGuid());
			m_owner.Set<uint32>(object_fields::BuybackPrice_1 + fieldSlot, item->GetEntry().sellprice() * stacks);
			m_owner.Set<uint32>(object_fields::BuybackTimestamp_1 + fieldSlot, slotTime + 30 * 3600);
		}

		// Quest check
		m_owner.OnQuestItemRemovedCredit(item->GetEntry(), stacks);

		return inventory_change_failure::Okay;
	}

	InventoryChangeFailure Inventory::RemoveItemByGUID(uint64 guid, uint16 stacks)
	{
		uint16 slot = 0;
		if (!FindItemByGUID(guid, slot))
		{
			return inventory_change_failure::InternalBagError;
		}

		return RemoveItem(slot, stacks);
	}

	InventoryChangeFailure Inventory::RestoreItem(const proto::ItemEntry &entry, const uint16 amount, const uint16 absoluteSlot)
	{
		ASSERT(amount >= 1 && amount <= entry.maxstack());

		// Puts the whole stack into a slot, or changes nothing
		const auto placeInSlot = [this, &entry, amount](const InventorySlot slot) -> bool
		{
			const uint16 target = slot.GetAbsolute();
			if (!slot.IsStorage() || GetItemAtSlot(target) || IsValidSlot(target, entry) != inventory_change_failure::Okay)
			{
				return false;
			}

			const auto item = m_itemFactory->CreateItem(entry, slot, amount);
			if (CanItemEnterSlot(target, *item) != inventory_change_failure::Okay)
			{
				return false;
			}

			m_itemCounter[entry.id()] += amount;
			AddItemToSlot(item, target);

			// Quest check
			m_owner.OnQuestItemAddedCredit(entry, amount);
			return true;
		};

		const InventorySlot origin = InventorySlot::FromAbsolute(absoluteSlot);
		if (placeInSlot(origin))
		{
			return inventory_change_failure::Okay;
		}

		// This stores all of it or nothing, so the full amount is still to be placed if it fails
		const InventoryChangeFailure result = CreateItems(entry, amount);
		if (result == inventory_change_failure::Okay || !origin.IsRealmBagContent())
		{
			return result;
		}

		for (uint8 bagSlot = player_realm_bag_slots::Start; bagSlot < player_realm_bag_slots::End; ++bagSlot)
		{
			const auto bag = GetBagAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, bagSlot).GetAbsolute());
			const uint32 slotCount = bag ? bag->GetSlotCount() : 0;
			for (uint32 slot = 0; slot < slotCount; ++slot)
			{
				if (placeInSlot(InventorySlot::FromRelative(bagSlot, static_cast<uint8>(slot))))
				{
					return inventory_change_failure::Okay;
				}
			}
		}

		return result;
	}

InventoryChangeFailure Inventory::IsValidSlot(uint16 slot, const proto::ItemEntry &entry) const
{
	const InventorySlot invSlot = InventorySlot::FromAbsolute(slot);

	// Delegate equipment slot validation to EquipmentManager
	if (invSlot.IsEquipment())
	{
		auto result = m_equipmentManager->ValidateEquipment(entry, invSlot);
		if (result.IsFailure())
		{
			return result.GetError();
		}

		// Additional check for two-handed weapons needing to store offhand
		if (invSlot.GetSlot() == player_equipment_slots::Mainhand &&
			entry.inventorytype() == inventory_type::TwoHandedWeapon)
		{
			auto offhand = GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Offhand).GetAbsolute());
			if (offhand)
			{
				// We need to be able to store the offhand weapon in the inventory
				auto storeResult = CanStoreItems(offhand->GetEntry());
				if (storeResult != inventory_change_failure::Okay)
				{
					return storeResult;
				}
			}
		}

		return inventory_change_failure::Okay;
	}

	if (invSlot.IsInventory())
	{
		// Inventory slots accept most items
		return inventory_change_failure::Okay;
	}

	if (invSlot.IsBag() || invSlot.IsBankBagContent() || invSlot.IsRealmBagContent())
	{
		// Validate bag
		auto bag = GetBagAtSlot(slot);
		if (!bag)
		{
			return inventory_change_failure::ItemDoesNotGoToSlot;
		}

		if (invSlot.GetSlot() >= bag->GetSlotCount())
		{
			return inventory_change_failure::ItemDoesNotGoToSlot;
		}

		if (bag->GetEntry().inventorytype() == inventory_type::Quiver &&
			entry.inventorytype() != inventory_type::Ammo)
		{
			return inventory_change_failure::OnlyAmmoCanGoHere;
		}

		return inventory_change_failure::Okay;
	}

	if (invSlot.IsBagPack())
	{
		if (entry.inventorytype() != inventory_type::Bag &&
			entry.inventorytype() != inventory_type::Quiver)
		{
			return inventory_change_failure::NotABag;
		}

		if (!IsBagSlotUnlocked(invSlot.GetSlot(), m_owner.GetExtraBagSlotCount(), m_owner.GetRealmBagSlotCount()))
		{
			return inventory_change_failure::MustPurchaseThatBagSlot;
		}

		// Make sure that we have only up to one quiver equipped at a time
		if (entry.inventorytype() == inventory_type::Quiver)
		{
			if (HasEquippedQuiver())
				return inventory_change_failure::CanEquipOnlyOneQuiver;
		}

		auto bagItem = GetItemAtSlot(slot);
		if (bagItem)
		{
			if (bagItem->GetTypeId() != ObjectTypeId::Container)
			{
				// Return code valid? ...
				return inventory_change_failure::NotABag;
			}

			auto castedBag = std::static_pointer_cast<GameBagS>(bagItem);
			ASSERT(castedBag);

			if (!castedBag->IsEmpty())
			{
				return inventory_change_failure::CanOnlyDoWithEmptyBags;
			}
		}

		return inventory_change_failure::Okay;
	}

	if (invSlot.IsBankItem())
	{
		// Bank item slots accept any item, including unequipped bags
		return inventory_change_failure::Okay;
	}

	if (invSlot.IsBankBag())
	{
		if (entry.inventorytype() != inventory_type::Bag &&
			entry.inventorytype() != inventory_type::Quiver)
		{
			return inventory_change_failure::NotABag;
		}

		// Bank bag slots have to be purchased one by one before they can be used
		const uint8 slotIndex = invSlot.GetSlot() - player_bank_bag_slots::Start;
		if (slotIndex >= m_owner.GetBankBagSlotCount())
		{
			return inventory_change_failure::MustPurchaseThatBagSlot;
		}

		return inventory_change_failure::Okay;
	}

	if (invSlot.IsRealmBag())
	{
		return m_validator->ValidateSlotPlacement(invSlot, entry).GetError();
	}

	return inventory_change_failure::InternalBagError;
}

	InventoryChangeFailure Inventory::CanItemEnterSlot(const uint16 slot, const GameItemS &item) const
	{
		const InventorySlot invSlot = InventorySlot::FromAbsolute(slot);
		if (!invSlot.IsRealmBag() && !invSlot.IsRealmBagContent())
		{
			return inventory_change_failure::Okay;
		}

		return CanItemEnterRealmBag(item.Get<uint32>(object_fields::ItemFlags), item.GetEntry().itemclass());
	}

	InventoryChangeFailure Inventory::CanStoreItems(const proto::ItemEntry &entry, uint16 amount) const
	{
		// Same checks CreateItems performs, so that a successful answer here means CreateItems cannot fail
		// for lack of space (stackable items may already fill every stack and slot).
		const uint16 count = (amount == 0 ? 1 : amount);
		if (const auto result = ValidateItemLimits(entry, count); result != inventory_change_failure::Okay)
		{
			return result;
		}

		ItemSlotInfo slotInfo;
		return FindAvailableSlots(entry, count, slotInfo);
	}

	InventoryChangeFailure Inventory::CanStoreItems(const std::vector<std::pair<const proto::ItemEntry *, uint16>> &items) const
	{
		uint32 requiredEmptySlots = 0;

		for (const auto &pair : items)
		{
			const proto::ItemEntry *entry = pair.first;
			ASSERT(entry);

			const uint16 count = (pair.second == 0 ? 1 : pair.second);
			if (const auto result = ValidateItemLimits(*entry, count); result != inventory_change_failure::Okay)
			{
				return result;
			}

			ItemSlotInfo slotInfo;
			if (const auto result = FindAvailableSlots(*entry, count, slotInfo); result != inventory_change_failure::Okay)
			{
				return result;
			}

			// Two different entries never share a stack, so the empty slots are the only resource
			// they compete for: count how many of them this entry still needs once its existing
			// stacks have been topped up.
			const uint16 maxStack = (entry->maxstack() == 0 ? 1 : static_cast<uint16>(entry->maxstack()));
			const uint32 emptySlotStacks = static_cast<uint32>(slotInfo.emptySlots.size()) * maxStack;
			const uint32 existingStackSpace = (slotInfo.availableStacks > emptySlotStacks ? slotInfo.availableStacks - emptySlotStacks : 0);
			const uint32 remaining = (count > existingStackSpace ? count - existingStackSpace : 0);
			requiredEmptySlots += (remaining + maxStack - 1) / maxStack;
		}

		if (requiredEmptySlots > m_slotManager->CountFreeSlots())
		{
			return inventory_change_failure::InventoryFull;
		}

		return inventory_change_failure::Okay;
	}

	uint16 Inventory::GetFreeSlotCount() const
	{
		return m_slotManager->CountFreeSlots();
	}

	uint16 Inventory::GetItemCount(const uint32 itemId) const noexcept
	{
		const auto it = m_itemCounter.find(itemId);
		return (it != m_itemCounter.end() ? it->second : 0);
	}

	bool Inventory::HasEquippedQuiver() const
	{
		for (const uint8 slot : CarriedBagSlots)
		{
			const auto testBag = GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, slot).GetAbsolute());
			if (testBag && testBag->GetEntry().inventorytype() == inventory_type::Quiver)
			{
				return true;
			}
		}

		return false;
	}

	std::optional<InventorySlot> Inventory::FindFreeBagPackSlot() const
	{
		for (const uint8 subslot : CarriedBagSlots)
		{
			if (!IsBagSlotUnlocked(subslot, m_owner.GetExtraBagSlotCount(), m_owner.GetRealmBagSlotCount()))
			{
				continue;
			}

			const InventorySlot slot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, subslot);
			if (!GetItemAtSlot(slot.GetAbsolute()))
			{
				return slot;
			}
		}

		return std::nullopt;
	}

	std::shared_ptr<GameItemS> Inventory::GetItemAtSlot(uint16 absoluteSlot) const noexcept
	{
		if (const auto it = m_itemsBySlot.find(absoluteSlot); it != m_itemsBySlot.end())
		{
			return it->second;
		}
		
		return nullptr;
	}

	std::shared_ptr<GameBagS> Inventory::GetBagAtSlot(uint16 absolute_slot) const noexcept
	{
		const InventorySlot slot = InventorySlot::FromAbsolute(absolute_slot);
		if (!slot.IsBagPack() && !slot.IsBankBag() && !slot.IsRealmBag())
		{
			// Convert bag slot to bag pack slot which is 0xFFXX where XX is the bag slot id
			absolute_slot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, static_cast<uint8>(absolute_slot >> 8)).GetAbsolute();
		}

		auto it = m_itemsBySlot.find(absolute_slot);
		if (it != m_itemsBySlot.end() && it->second->GetTypeId() == ObjectTypeId::Container)
		{
			return std::dynamic_pointer_cast<GameBagS>(it->second);
		}

		return nullptr;
	}

	std::shared_ptr<GameItemS> Inventory::GetWeaponByAttackType(WeaponAttack attackType, bool nonbroken, bool usable) const
	{
		uint8 slot;

		switch (attackType)
		{
		case weapon_attack::BaseAttack:
			slot = player_equipment_slots::Mainhand;
			break;
		case weapon_attack::OffhandAttack:
			slot = player_equipment_slots::Offhand;
			break;
		case weapon_attack::RangedAttack:
			slot = player_equipment_slots::Ranged;
			break;
		}

		std::shared_ptr<GameItemS> item = GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, slot).GetAbsolute());

		if (!item || (item->GetEntry().inventorytype() != inventory_type::Weapon &&
			item->GetEntry().inventorytype() != inventory_type::MainHandWeapon && 
			item->GetEntry().inventorytype() != inventory_type::OffHandWeapon && 
			item->GetEntry().inventorytype() != inventory_type::TwoHandedWeapon))
		{
			return nullptr;
		}

		// Check proficiency using the data-driven system
		uint32 requiredProficiencyId = 0;
		if (item->GetEntry().has_requiredproficiency() && item->GetEntry().requiredproficiency() > 0)
		{
			requiredProficiencyId = item->GetEntry().requiredproficiency();
		}
		else if (item->GetEntry().has_subclass())
		{
			const auto* subclass = GetProject().itemSubclasses.getById(item->GetEntry().subclass());
			if (subclass && subclass->has_requiredproficiency())
			{
				requiredProficiencyId = subclass->requiredproficiency();
			}
		}
		
		if (requiredProficiencyId > 0 && !m_owner.HasProficiency(requiredProficiencyId))
		{
			return nullptr; // No proficiency for this weapon type
		}

		if (nonbroken && item->IsBroken())
		{
			return nullptr;
		}

		if (usable && !m_owner.CanUseWeapon(attackType))
		{
			return nullptr;
		}

		return item;
	}

	bool Inventory::FindItemByGUID(uint64 guid, uint16 &out_slot) const
	{
		for (auto &item : m_itemsBySlot)
		{
			if (item.second->GetGuid() == guid)
			{
				out_slot = item.first;
				return true;
			}
		}

		return false;
	}

	uint32 Inventory::RepairAllItems()
	{
		uint32 totalCost = 0;

		// Repair everything equipped and in main bag
		for (uint8 slot = player_equipment_slots::Start; slot < player_inventory_pack_slots::End; ++slot)
		{
			totalCost += RepairItem(InventorySlot::FromRelative(player_inventory_slots::Bag_0, slot).GetAbsolute());
		}

		// Also check equipped bag contents
		for (const uint8 bagSlot : CarriedBagSlots)
		{
			const uint16 absoluteBagSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, bagSlot).GetAbsolute();

			// Check if bag exists
			auto bag = std::static_pointer_cast<GameBagS>(GetItemAtSlot(absoluteBagSlot));
			if (!bag)
			{
				continue;
			}

			// Iterate bag items
			for (uint8 bagItemSlot = 0; bagItemSlot < static_cast<uint8>(bag->GetSlotCount()); ++bagItemSlot)
			{
				totalCost += RepairItem(InventorySlot::FromRelative(bagSlot, bagItemSlot).GetAbsolute());
			}
		}

		return totalCost;
	}

	uint32 Inventory::RepairItem(uint16 absoluteSlot)
	{
		uint32 totalCost = 0;

		// Look for item instance
		auto item = GetItemAtSlot(absoluteSlot);
		if (!item)
		{
			return totalCost;
		}

		// Get max durability
		const uint32 maxDurability = item->GetEntry().durability();
		if (maxDurability == 0)
		{
			return totalCost;
		}

		// Get current durability
		const uint32 durability = item->Get<uint32>(object_fields::Durability);
		if (durability >= maxDurability)
		{
			return totalCost;
		}

		// Okay, we have something to repair
		// TODO: Calculate repair cost and try to consume money

		// Repair the item and notify the owner
		item->Set<uint32>(object_fields::Durability, maxDurability);
		itemInstanceUpdated(std::cref(item), 0);

		// Reapply item stats if needed
		if (durability == 0 && InventorySlot::FromAbsolute(absoluteSlot).IsEquipment())
		{
			m_owner.ApplyItemStats(*item, true);
		}

		return totalCost;
	}

	void Inventory::ApplyAllEquippedItemStats(bool apply)
	{
		for (uint8 subslot = player_equipment_slots::Start; subslot < player_equipment_slots::End; ++subslot)
		{
			const InventorySlot slot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, subslot);
			auto item = GetItemAtSlot(slot.GetAbsolute());
			if (!item)
			{
				continue;
			}

			// ApplyItemStats itself gates on the owner's current proficiency (and item durability), so
			// removing while the old proficiencies hold and re-applying after they have been pruned to
			// the new class is enough to leave only the new class's usable items contributing stats.
			m_owner.ApplyItemStats(*item, apply);
		}
	}

	void Inventory::RevalidateEquippedItems()
	{
		ItemValidator& validator = GetValidator();

		for (uint8 subslot = player_equipment_slots::Start; subslot < player_equipment_slots::End; ++subslot)
		{
			const InventorySlot slot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, subslot);
			auto item = GetItemAtSlot(slot.GetAbsolute());
			if (!item)
			{
				continue;
			}

			const proto::ItemEntry& entry = item->GetEntry();
			const bool usable = validator.IsEquippedItemUsable(entry, slot);
			const bool currentlyDisabled = (item->Get<uint32>(object_fields::ItemFlags) & item_flags::Disabled) != 0;

			// Stat contribution is handled separately (the proficiency guard in ApplyItemStats keeps
			// disabled items from contributing); this pass only manages the visual, item-set effect and
			// the replicated Disabled flag the client uses to render the item as unusable.
			if (!usable && !currentlyDisabled)
			{
				// The active class can no longer use this item: hide its visual (so the 3D model and
				// display id no longer show it), drop any set effect, and flag it as disabled. The item
				// stays in its slot but is inert.
				HandleItemSetEffects(item, false);
				UpdateEquipmentVisual(subslot, 0, 0);
				item->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Disabled);
				itemInstanceUpdated(item, slot.GetAbsolute());
			}
			else if (usable && currentlyDisabled)
			{
				// The active class can use this item again: restore its visual and set effect and clear
				// the disabled flag.
				HandleItemSetEffects(item, true);
				UpdateEquipmentVisual(subslot, entry.id(), item->Get<uint64>(object_fields::Creator));
				item->RemoveFlag<uint32>(object_fields::ItemFlags, item_flags::Disabled);
				itemInstanceUpdated(item, slot.GetAbsolute());
			}
		}
	}

	void Inventory::AddRealmData(const ItemData &data)
	{
		m_realmData.push_back(data);
	}

	void Inventory::ConstructFromRealmData(std::vector<GameObjectS *> &out_items)
	{
		// Reconstruct realm data if available
		if (!m_realmData.empty())
		{
			// World instance has to be ready
			auto *world = m_owner.GetWorldInstance();
			if (!world)
			{
				return;
			}

			// We need to store bag items for later, since we first need to create all bags
			std::map<uint16, std::shared_ptr<GameItemS>> bagItems;

			// Iterate through all entries
			for (auto &data : m_realmData)
			{
				auto *entry = m_owner.GetProject().items.getById(data.entry);
				if (!entry)
				{
					ELOG("Could not find item " << data.entry);
					continue;
				}

				// Create a new item instance
				std::shared_ptr<GameItemS> item;
				if (entry->inventorytype() == inventory_type::Bag ||
					entry->inventorytype() == inventory_type::Quiver)
				{
					item = std::make_shared<GameBagS>(m_owner.GetProject(), *entry);
				}
				else
				{
					item = std::make_shared<GameItemS>(m_owner.GetProject(), *entry);
				}

				auto newItemId = world->GetItemIdGenerator().GenerateId();
				item->Initialize();
				item->Set<uint64>(object_fields::Guid, CreateEntryGUID(newItemId, entry->id(), GuidType::Item));
				item->Set<uint64>(object_fields::ItemOwner, m_owner.GetGuid());
				item->Set<uint64>(object_fields::Creator, data.creator);
				item->Set<uint64>(object_fields::Contained, m_owner.GetGuid());
				item->Set<uint32>(object_fields::Durability, data.durability);
				// Restore persisted flags (includes the Bound flag for BoP and previously-equipped BoE items).
				// Re-derive BindWhenPickedUp in case the DB row predates the flags column.
				uint32 restoredFlags = data.flags;
				// The Disabled flag is runtime-only: equipped items are always loaded in their usable
				// (stats-applied) state and re-evaluated against the live class on spawn, so never
				// restore a stale Disabled bit from persistence.
				restoredFlags &= ~static_cast<uint32>(item_flags::Disabled);
				if (entry->bonding() == item_binding::BindWhenPickedUp)
				{
					restoredFlags |= item_flags::Bound;
				}
				if (restoredFlags != 0)
				{
					item->AddFlag<uint32>(object_fields::ItemFlags, restoredFlags);
				}

				// Add this item to the inventory slot
				ASSERT(!m_itemsBySlot.contains(data.slot) && "Item slot already in use by another item - duplicate slot assignment!");
				m_itemsBySlot[data.slot] = item;

				// Determine slot
				const InventorySlot invSlot = InventorySlot::FromAbsolute(data.slot);

				const uint8 bag = invSlot.GetBag();
				const uint8 subslot = invSlot.GetSlot();

				if (bag == player_inventory_slots::Bag_0)
				{
					if (InventorySlot::FromAbsolute(data.slot).IsBagPack())
					{
						m_owner.ApplyItemStats(*item, true);
					}

					if (InventorySlot::FromAbsolute(data.slot).IsEquipment())
					{
						m_owner.Set<uint64>(GetInventorySlotField(subslot), item->GetGuid());
						m_owner.Set<uint32>(GetVisibleItemField(subslot), item->GetEntry().id());
						m_owner.Set<uint64>(GetVisibleItemCreatorField(subslot), item->Get<uint64>(object_fields::Creator));
						m_owner.ApplyItemStats(*item, true);
						if (item->GetEntry().itemset() != 0)
						{
							OnSetItemEquipped(item->GetEntry().itemset());
						}

						// Apply bonding
						if (entry->bonding() == item_binding::BindWhenEquipped)
						{
							item->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);
						}
					}
					else if (InventorySlot::FromAbsolute(data.slot).IsInventory() ||
							 InventorySlot::FromAbsolute(data.slot).IsBankItem() ||
							 InventorySlot::FromAbsolute(data.slot).IsBankBag() ||
							 InventorySlot::FromAbsolute(data.slot).IsRealmBag())
					{
						m_owner.Set<uint64>(GetInventorySlotField(subslot), item->GetGuid());
					}
					else if (InventorySlot::FromAbsolute(data.slot).IsBagPack() && item->GetTypeId() == ObjectTypeId::Container)
					{
						m_owner.Set<uint64>(GetInventorySlotField(subslot), item->GetGuid());

						// Apply bonding
						if (entry->bonding() == item_binding::BindWhenEquipped)
						{
							item->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);
						}
					}
				}
				else if (InventorySlot::FromAbsolute(data.slot).IsBag() ||
						 InventorySlot::FromAbsolute(data.slot).IsBankBagContent() ||
						 InventorySlot::FromAbsolute(data.slot).IsRealmBagContent())
				{
					bagItems[data.slot] = item;
				}

				// Modify stack count
				(void)item->AddStacks(data.stackCount - 1);
				m_itemCounter[data.entry] += data.stackCount;

				// Watch for item despawn packet
				m_itemDespawnSignals[item->GetGuid()] = item->despawned.connect(std::bind(&Inventory::OnItemDespawned, this, std::placeholders::_1));

				item->ClearFieldChanges();

				// Notify
				out_items.push_back(item.get());

				// Quest check
				// m_owner.onQuestItemAddedCredit(item->GetEntry(), data.stackCount);
			}

			// Clear realm data since we don't need it any more
			m_realmData.clear();

			// Store items in bags
			for (auto &pair : bagItems)
			{
				auto bag = GetBagAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, pair.first >> 8).GetAbsolute());
				if (!bag)
				{
					ELOG("Could not find bag at slot " << pair.first << ": Maybe this bag is sent after the item");
				}
				else
				{
					pair.second->Set<uint64>(object_fields::Contained, bag->GetGuid());
					bag->Set<uint64>(object_fields::Slot_1 + ((pair.first & 0xFF) * 2), pair.second->GetGuid());
					bag->ClearFieldChanges();
				}
			}
		}
	}

	void Inventory::ForEachBag(const BagCallbackFunc &callback) const
	{
		if (!callback(player_inventory_slots::Bag_0, player_inventory_pack_slots::Start, player_inventory_pack_slots::End))
		{
			return;
		}

		for (const uint8 bag : CarriedBagSlots)
		{
			const auto bagInst = GetBagAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, bag).GetAbsolute());
			if (!bagInst || bagInst->GetSlotCount() == 0)
			{
				continue;
			}

			if (!callback(bag, 0, static_cast<uint8>(bagInst->GetSlotCount())))
			{
				return;
			}
		}
	}

	void Inventory::OnItemDespawned(GameObjectS &object)
	{
		if (object.GetTypeId() != ObjectTypeId::Item &&
			object.GetTypeId() != ObjectTypeId::Container)
		{
			return;
		}

		// Find item slot by guid
		uint16 slot = 0;
		if (!FindItemByGUID(object.GetGuid(), slot))
		{
			WLOG("Could not find item by slot!");
			return;
		}

		// Destroy this item
		RemoveItem(slot);
	}

	void Inventory::OnSetItemEquipped(uint32 set)
	{
	}

	void Inventory::OnSetItemUnequipped(uint32 set)
	{
	}

	io::Writer &operator<<(io::Writer &w, Inventory const &object)
	{
		if (object.m_realmData.empty())
		{
			// Inventory has actual item instances, so we serialize this object for realm usage.
			// Buyback slots only exist for the duration of a world session: they are dropped here
			// so that neither a logout nor a world node change carries them over.
			uint16 itemCount = 0;
			for (const auto &pair : object.m_itemsBySlot)
			{
				if (!InventorySlot::FromAbsolute(pair.first).IsBuyBack())
				{
					++itemCount;
				}
			}

			w << io::write<uint16>(itemCount);
			for (const auto &pair : object.m_itemsBySlot)
			{
				if (InventorySlot::FromAbsolute(pair.first).IsBuyBack())
				{
					continue;
				}

				ItemData data;
				data.entry = pair.second->GetEntry().id();
				data.slot = pair.first;
				data.stackCount = pair.second->GetStackCount();
				data.creator = pair.second->Get<uint64>(object_fields::Creator);
				data.contained = pair.second->Get<uint64>(object_fields::Contained);
				data.durability = pair.second->Get<uint32>(object_fields::Durability);
				data.randomPropertyIndex = 0;
				data.randomSuffixIndex = 0;
				data.flags = pair.second->Get<uint32>(object_fields::ItemFlags);
				w << data;
			}
		}
		else
		{
			// Inventory has realm data left, and no item instances
			w << io::write<uint16>(object.m_realmData.size());
			for (const auto &data : object.m_realmData)
			{
				w << data;
			}
		}

		return w;
	}

	io::Reader &operator>>(io::Reader &r, Inventory &object)
	{
		object.m_itemsBySlot.clear();
		object.m_itemCounter.clear();
		object.m_realmData.clear();

		// Read amount of items
		uint16 itemCount = 0;
		r >> io::read<uint16>(itemCount);

		// Read realm data
		object.m_realmData.resize(itemCount);
		for (uint16 i = 0; i < itemCount; ++i)
		{
			r >> object.m_realmData[i];
		}

		return r;
	}

	// Helper method to validate bag is empty
	InventoryChangeFailure Inventory::ValidateBagEmpty(std::shared_ptr<GameItemS> item) const
	{
		if (item && item->IsContainer())
		{
			if (!std::static_pointer_cast<GameBagS>(item)->IsEmpty())
			{
				return inventory_change_failure::CanOnlyDoWithEmptyBags;
			}
		}
		return inventory_change_failure::Okay;
	}

	// Helper method to validate swap prerequisites
	InventoryChangeFailure Inventory::ValidateSwapPrerequisites(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB)
	{
		if (!srcItem)
		{
			return inventory_change_failure::ItemNotFound;
		}

		if (!m_owner.IsAlive())
		{
			return inventory_change_failure::YouAreDead;
		}

		// Validate both items are empty if they are bags
		if (auto result = ValidateBagEmpty(srcItem); result != inventory_change_failure::Okay)
		{
			return result;
		}

		if (auto result = ValidateBagEmpty(dstItem); result != inventory_change_failure::Okay)
		{
			return result;
		}

		// Trying to put an equipped bag or a realm bag out of its kind of slots?
		if ((InventorySlot::FromAbsolute(slotA).IsBagPack() && !InventorySlot::FromAbsolute(slotB).IsBagPack()) ||
			(InventorySlot::FromAbsolute(slotA).IsRealmBag() && !InventorySlot::FromAbsolute(slotB).IsRealmBag()))
		{
			// Check that the new slot is not inside the bag itself
			const auto &bag = GetBagAtSlot(slotB);
			if (bag && bag == srcItem)
			{
				return inventory_change_failure::BagsCantBeWrapped;
			}
		}

		// Can't change equipment while in combat (except weapons)
		if (m_owner.IsInCombat() && InventorySlot::FromAbsolute(slotA).IsEquipment())
		{
			const uint8 equipSlot = slotA & 0xFF;
			if (equipSlot != player_equipment_slots::Mainhand &&
				equipSlot != player_equipment_slots::Offhand &&
				equipSlot != player_equipment_slots::Ranged)
			{
				return inventory_change_failure::NotInCombat;
			}
		}

		// Verify destination slot for source item
		auto result = IsValidSlot(slotB, srcItem->GetEntry());
		if (result != inventory_change_failure::Okay)
		{
			return result;
		}

		// If there is an item in the destination slot, also verify the source slot
		if (dstItem)
		{
			result = IsValidSlot(slotA, dstItem->GetEntry());
			if (result != inventory_change_failure::Okay)
			{
				return result;
			}
		}

		return inventory_change_failure::Okay;
	}

	// Helper method to check if two items can be merged
	bool Inventory::CanMergeItems(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem) const
	{
		if (!srcItem || !dstItem)
		{
			return false;
		}

		// Must be same item type
		if (srcItem->GetEntry().id() != dstItem->GetEntry().id())
		{
			return false;
		}

		const uint32 maxStack = srcItem->GetEntry().maxstack();
		return maxStack > 1 && maxStack > dstItem->GetStackCount();
	}

	void Inventory::RemoveItemFromSlot(const uint16 slot)
	{
		const auto item = GetItemAtSlot(slot);
		if (!item)
		{
			return;
		}

		m_itemDespawnSignals.erase(item->GetGuid());
		m_itemsBySlot.erase(slot);
		UpdateSlotContents(slot, nullptr);
		itemInstanceDestroyed(item, slot);
	}

	// Helper method to perform the actual item swap
	void Inventory::PerformItemSwap(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB)
	{
		// Handle 2-handed weapon equipping in mainhand slot
		if (InventorySlot::FromAbsolute(slotB).IsEquipment() && (slotB & 0xFF) == player_equipment_slots::Mainhand &&
			srcItem && srcItem->GetEntry().inventorytype() == inventory_type::TwoHandedWeapon)
		{
			auto offhandSlot = InventorySlot::FromRelative(player_inventory_slots::Bag_0, player_equipment_slots::Offhand).GetAbsolute();
			auto offhandItem = GetItemAtSlot(offhandSlot);

			if (offhandItem)
			{
				// Find an empty inventory slot for the offhand item
				uint16 emptySlot = FindEmptySlot();
				if (emptySlot != 0)
				{
					// Move offhand item to inventory
					UpdateSlotContents(offhandSlot, nullptr);
					UpdateSlotContents(emptySlot, offhandItem);

					// Update internal map
					m_itemsBySlot.erase(offhandSlot);
					m_itemsBySlot[emptySlot] = offhandItem;

					// Apply equipment effects for unequipping offhand
					ApplyEquipmentEffects(offhandItem, nullptr, offhandSlot, emptySlot);

					// Notify about the offhand item move
					itemInstanceUpdated(offhandItem, emptySlot);
				}
				else
				{
					// This should not happen as IsValidSlot should have prevented this,
					// but adding a safeguard just in case
					ELOG("Failed to find empty slot for offhand item when equipping 2-handed weapon");
				}
			}
		}

		// Update slot A with destination item
		UpdateSlotContents(slotA, dstItem);

		// Update slot B with source item
		UpdateSlotContents(slotB, srcItem);

		// Swap items in internal map
		std::swap(m_itemsBySlot[slotA], m_itemsBySlot[slotB]);

		// Handle empty slot case
		if (!dstItem)
		{
			m_itemsBySlot.erase(slotA);
		}

		// Apply item stats and visuals
		ApplySwapEffects(srcItem, dstItem, slotA, slotB);

		// Fire signals for the swap - these need to fire unconditionally
		// UpdateSlotContents only fires if container ownership changes, which isn't always the case
		if (srcItem)
		{
			itemInstanceUpdated(srcItem, slotB);
		}
		if (dstItem)
		{
			itemInstanceUpdated(dstItem, slotA);
		}
	}

	// Helper method to update item's contained GUID if needed
	void Inventory::UpdateItemContained(std::shared_ptr<GameItemS> item, uint64 containerGuid, uint16 slot)
	{
		if (item && item->Get<uint64>(object_fields::Contained) != containerGuid)
		{
			item->Set<uint64>(object_fields::Contained, containerGuid);
			itemInstanceUpdated(item, slot);
		}
	}

	// Helper method to update slot contents
	void Inventory::UpdateSlotContents(uint16 slot, std::shared_ptr<GameItemS> item)
	{
		const InventorySlot invSlot = InventorySlot::FromAbsolute(slot);
		
		if (invSlot.IsEquipment() || invSlot.IsInventory() || invSlot.IsBagPack() || invSlot.IsBankItem() || invSlot.IsBankBag() || invSlot.IsRealmBag())
		{
			m_owner.Set<uint64>(GetInventorySlotField(static_cast<uint8>(slot & 0xFF)), item ? item->GetGuid() : 0);
			UpdateItemContained(item, m_owner.GetGuid(), slot);
		}
		else if (invSlot.IsBag() || invSlot.IsBankBagContent() || invSlot.IsRealmBagContent())
		{
			auto bag = GetBagAtSlot(slot);
			if (bag)
			{
				bag->Set<uint64>(object_fields::Slot_1 + (slot & 0xFF) * 2, item ? item->GetGuid() : 0);
				itemInstanceUpdated(bag, InventorySlot::FromRelative(player_inventory_slots::Bag_0, slot >> 8).GetAbsolute());
				UpdateItemContained(item, bag->GetGuid(), slot);
			}
		}
	}

	// Helper method to apply swap effects (stats, visuals, bonding)
	void Inventory::ApplySwapEffects(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB)
	{
		const InventorySlot invSlotA = InventorySlot::FromAbsolute(slotA);
		const InventorySlot invSlotB = InventorySlot::FromAbsolute(slotB);
		
		// Apply bag stats
		if (invSlotA.IsBagPack())
		{
			m_owner.ApplyItemStats(*srcItem, false);
			if (dstItem)
			{
				m_owner.ApplyItemStats(*dstItem, true);
			}
		}

		if (invSlotB.IsBagPack())
		{
			m_owner.ApplyItemStats(*srcItem, true);
			if (dstItem)
			{
				m_owner.ApplyItemStats(*dstItem, false);
			}
		}

		// Update equipment visuals and stats
		ApplyEquipmentEffects(srcItem, dstItem, slotA, slotB);
	}

	// Helper method to apply equipment effects
	void Inventory::ApplyEquipmentEffects(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB)
	{
		const InventorySlot invSlotA = InventorySlot::FromAbsolute(slotA);
		const InventorySlot invSlotB = InventorySlot::FromAbsolute(slotB);
		
		// Use EquipmentManager for equipment slots
		if (invSlotA.IsEquipment())
		{
			// Removing from equipment slot A
			m_equipmentManager->RemoveEquipmentEffects(srcItem, invSlotA);

			// Equipping into equipment slot A (if dstItem exists)
			if (dstItem)
			{
				m_equipmentManager->ApplyEquipmentEffects(dstItem, nullptr, invSlotA);
			}
		}

		if (invSlotB.IsEquipment())
		{
			// Equipping into equipment slot B
			m_equipmentManager->ApplyEquipmentEffects(srcItem, dstItem, invSlotB);

			// Notify if binding was applied
			if (srcItem->GetEntry().bonding() == item_binding::BindWhenEquipped)
			{
				itemInstanceUpdated(srcItem, slotB);
			}
		}

		// Handle binding for bag pack slots. The bag that comes back in a swap is put on as well.
		if (invSlotB.IsBagPack() && srcItem->GetEntry().bonding() == item_binding::BindWhenEquipped)
		{
			srcItem->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);
		}

		if (invSlotA.IsBagPack() && dstItem && dstItem->GetEntry().bonding() == item_binding::BindWhenEquipped)
		{
			dstItem->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);
		}
	}

	// Helper method to handle item set effects
	void Inventory::HandleItemSetEffects(std::shared_ptr<GameItemS> item, bool equipped)
	{
		// Delegate to context implementation
		if (item->GetEntry().itemset() != 0)
		{
			HandleItemSetEffect(item->GetEntry().itemset(), equipped);
		}
	}

	void Inventory::SetRepository(IInventoryRepository *repository) noexcept
	{
		m_repository = repository;
	}

	bool Inventory::SaveToRepository()
	{
		if (!m_repository)
		{
			// No repository configured - this is normal on Realm Server
			return false;
		}

		if (!m_isDirty)
		{
			// No changes to save
			return true;
		}

		ILOG("Saving inventory to repository (dirty flag set)");
		// Convert current inventory state to InventoryItemData
		std::vector<InventoryItemData> items;
		items.reserve(m_itemsBySlot.size());

		for (const auto &[slot, item] : m_itemsBySlot)
		{
			// Skip buyback slots - these are temporary
			if (InventorySlot::FromAbsolute(slot).IsBuyBack())
			{
				continue;
			}

			InventoryItemData data;
			data.entry = item->GetEntry().id();
			data.slot = slot;
			data.stackCount = static_cast<uint16>(item->Get<int32>(object_fields::StackCount));
			data.creator = item->Get<uint64>(object_fields::Creator);
			data.contained = item->Get<uint64>(object_fields::Contained);
			data.durability = item->Get<uint32>(object_fields::Durability);
			data.randomPropertyIndex = 0; // TODO: Implement if needed
			data.randomSuffixIndex = 0;	  // TODO: Implement if needed
			data.itemFlags = item->Get<uint32>(object_fields::ItemFlags);

			items.push_back(data);
		}

		ILOG("Prepared " << items.size() << " items to save (filtered from " << m_itemsBySlot.size() << " total slots)");

		// Use transaction for atomicity
		if (!m_repository->BeginTransaction())
		{
			ELOG("Failed to begin inventory transaction");
			return false;
		}

		// Save all items (Realm Server will delete-then-insert for clean state)
		const bool success = m_repository->SaveAllItems(m_owner.GetGuid(), items);
		if (success)
		{
			// Commit transaction
			if (!m_repository->Commit())
			{
				ELOG("Failed to commit inventory transaction");
				return false;
			}

			// Clear dirty flag
			m_isDirty = false;
			return true;
		}

		// Rollback on failure
		m_repository->Rollback();

		ELOG("Failed to save inventory items");

		return false;
	}

	void Inventory::MarkDirty() noexcept
	{
		m_isDirty = true;
	}

	bool Inventory::IsDirty() const noexcept
	{
		return m_isDirty;
	}

	// ============================================================================
	// IAddItemCommandContext Implementation
	// ============================================================================

	ItemValidator &Inventory::GetValidator()
	{
		return *m_validator;
	}

	SlotManager &Inventory::GetSlotManager()
	{
		return *m_slotManager;
	}

	InventoryCommandFactory &Inventory::GetCommandFactory() noexcept
	{
		return *m_commandFactory;
	}

	const InventoryCommandFactory &Inventory::GetCommandFactory() const noexcept
	{
		return *m_commandFactory;
	}

	// Note: AddItemToSlot is already implemented as a private helper method
	// and is now public with override keyword

	// ============================================================================
	// IRemoveItemCommandContext Implementation
	// ============================================================================

	void Inventory::RemoveItemFromSlot(uint16 slot, uint16 stacks, bool sold)
	{
		// Delegate to existing RemoveItem method
		RemoveItem(slot, stacks, sold);
	}

	// Note: GetItemAtSlot is already implemented and now has override keyword

	// ============================================================================
	// ISwapItemsCommandContext Implementation
	// ============================================================================

	void Inventory::SwapItemSlots(const uint16 slot1, const uint16 slot2)
	{
		const auto srcItem = GetItemAtSlot(slot1);
		const auto dstItem = GetItemAtSlot(slot2);

		// Try to merge stacks if possible
		if (dstItem && CanMergeItems(srcItem, dstItem))
		{
			MergeStacks(slot1, slot2);
			return;
		}

		// Perform the actual swap
		PerformItemSwap(srcItem, dstItem, slot1, slot2);
	}

	bool Inventory::SplitStack(uint16 sourceSlot, uint16 destSlot, uint16 count)
	{
		// Get the source item
		auto sourceItem = GetItemAtSlot(sourceSlot);
		if (!sourceItem)
		{
			return false;
		}

		// Check if destination slot is empty
		auto destItem = GetItemAtSlot(destSlot);
		if (destItem)
		{
			return false; // Destination must be empty for split
		}

		// Check if we have enough stacks to split
		const uint16 currentStacks = sourceItem->Get<uint32>(object_fields::StackCount);
		if (count == 0 || count >= currentStacks)
		{
			return false; // Can't split nothing, all or more than we have
		}

		// Get item entry for validation (returns reference, not pointer)
		const auto &entry = sourceItem->GetEntry();

		// Validate destination slot
		if (IsValidSlot(destSlot, entry) != inventory_change_failure::Okay)
		{
			return false;
		}

		// The new item needs an id from the world instance
		if (!m_owner.GetWorldInstance())
		{
			return false;
		}

		auto newItem = m_itemFactory->CreateItem(entry, InventorySlot::FromAbsolute(destSlot), count);
		newItem->Set<uint64>(object_fields::Creator, sourceItem->Get<uint64>(object_fields::Creator));
		newItem->Set<uint32>(object_fields::Durability, sourceItem->Get<uint32>(object_fields::Durability));
		for (uint32 i = 0; i < 5; ++i)
		{
			newItem->Set<uint32>(object_fields::SpellCharges + i, sourceItem->Get<uint32>(object_fields::SpellCharges + i));
		}

		// The instance flags carry Bound: a fresh item starts from the entry's flags, so without this
		// splitting a soulbound stack produced a tradeable, mailable half.
		newItem->Set<uint32>(object_fields::ItemFlags, sourceItem->Get<uint32>(object_fields::ItemFlags));

		// Reduce source stack
		sourceItem->Set(object_fields::StackCount, static_cast<int32>(currentStacks - count));

		// Add new item to destination
		AddItemToSlot(newItem, destSlot);

		// Fire update signal for source
		itemInstanceUpdated(sourceItem, sourceSlot);

		return true;
	}

	bool Inventory::MergeStacks(uint16 sourceSlot, uint16 destSlot)
	{
		// Get both items
		auto sourceItem = GetItemAtSlot(sourceSlot);
		auto destItem = GetItemAtSlot(destSlot);

		if (!sourceItem || !destItem)
		{
			return false;
		}

		// Check if they're the same item type (GetEntry returns reference)
		const auto &sourceEntry = sourceItem->GetEntry();
		const auto &destEntry = destItem->GetEntry();

		if (sourceEntry.id() != destEntry.id())
		{
			return false;
		}

		// Get current stack counts
		const uint16 sourceStacks = sourceItem->Get<uint32>(object_fields::StackCount);
		const uint16 destStacks = destItem->Get<uint32>(object_fields::StackCount);
		const uint16 maxStack = sourceEntry.maxstack();

		// Check if destination is already full
		if (destStacks >= maxStack)
		{
			return false;
		}

		// Calculate how much we can merge
		const uint16 spaceInDest = maxStack - destStacks;
		const uint16 amountToMerge = std::min(spaceInDest, sourceStacks);

		// Update destination stack. If a bound item goes in, the whole stack is bound: otherwise
		// merging would turn bound items into tradeable ones.
		destItem->Set(object_fields::StackCount, static_cast<int32>(destStacks + amountToMerge));
		if (sourceItem->Get<uint32>(object_fields::ItemFlags) & item_flags::Bound)
		{
			destItem->AddFlag<uint32>(object_fields::ItemFlags, item_flags::Bound);
		}
		itemInstanceUpdated(destItem, destSlot);

		// Update or remove source
		if (amountToMerge >= sourceStacks)
		{
			// Remove source item completely
			RemoveItemFromSlot(sourceSlot);
		}
		else
		{
			// Reduce source stack
			sourceItem->Set(object_fields::StackCount, static_cast<int32>(sourceStacks - amountToMerge));
			itemInstanceUpdated(sourceItem, sourceSlot);
		}

		return true;
	}

	InventoryChangeFailure Inventory::SortCarriedItems()
	{
		// The own bags and the realm bags, which all characters of the account share, are sorted each for
		// themselves, so that sorting never moves or merges an item from one kind into the other.
		std::vector<uint16> ownSlots;
		ForEachBag([this, &ownSlots](const uint8 bag, const uint8 slotStart, const uint8 slotEnd) -> bool
		{
			// Quivers only take ammo, so they keep their content.
			if (bag != player_inventory_slots::Bag_0)
			{
				const auto bagItem = GetItemAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, bag).GetAbsolute());
				if (bagItem && bagItem->GetEntry().inventorytype() == inventory_type::Quiver)
				{
					return true;
				}
			}

			for (uint8 slot = slotStart; slot < slotEnd; ++slot)
			{
				ownSlots.push_back(InventorySlot::FromRelative(bag, slot).GetAbsolute());
			}

			return true;
		});

		// Realm bags are never quivers.
		std::vector<uint16> realmSlots;
		for (uint8 bag = player_realm_bag_slots::Start; bag < player_realm_bag_slots::End; ++bag)
		{
			const auto bagInst = GetBagAtSlot(InventorySlot::FromRelative(player_inventory_slots::Bag_0, bag).GetAbsolute());
			const uint32 slotCount = bagInst ? bagInst->GetSlotCount() : 0;
			for (uint32 slot = 0; slot < slotCount; ++slot)
			{
				realmSlots.push_back(InventorySlot::FromRelative(bag, static_cast<uint8>(slot)).GetAbsolute());
			}
		}

		const InventoryChangeFailure ownResult = SortSlots(ownSlots);
		const InventoryChangeFailure realmResult = SortSlots(realmSlots);
		return ownResult != inventory_change_failure::Okay ? ownResult : realmResult;
	}

	InventoryChangeFailure Inventory::SortSlots(const std::vector<uint16>& slots)
	{
		std::vector<std::shared_ptr<GameItemS>> items;
		for (const uint16 slot : slots)
		{
			if (auto item = GetItemAtSlot(slot))
			{
				items.push_back(std::move(item));
			}
		}

		// Everything is planned and checked before the first item moves, so this either happens
		// completely or not at all.
		const InventorySortPlan plan = PlanInventorySort(items);
		if (!IsSortPlanLossless(items, plan) || plan.items.size() > slots.size())
		{
			ELOG("Sorting the inventory would create or lose items - nothing was changed");
			return inventory_change_failure::InternalBagError;
		}

		std::vector<std::pair<uint16, std::shared_ptr<GameItemS>>> mergedSlots;
		std::vector<uint16> changedSlots;
		for (size_t i = 0; i < slots.size(); ++i)
		{
			const auto oldItem = GetItemAtSlot(slots[i]);
			const auto newItem = i < plan.items.size() ? plan.items[i].item : nullptr;
			if (oldItem && std::find(plan.merged.begin(), plan.merged.end(), oldItem) != plan.merged.end())
			{
				mergedSlots.emplace_back(slots[i], oldItem);
			}

			if (oldItem != newItem)
			{
				changedSlots.push_back(slots[i]);
			}
		}

		// Move all items first: the notifications below must only ever see the finished inventory.
		for (const uint16 slot : slots)
		{
			m_itemsBySlot.erase(slot);
		}

		std::vector<uint16> changedStacks;
		for (size_t i = 0; i < plan.items.size(); ++i)
		{
			const auto& [item, stackCount] = plan.items[i];
			m_itemsBySlot[slots[i]] = item;
			if (item->GetStackCount() != stackCount)
			{
				item->Set<uint32>(object_fields::StackCount, stackCount);
				changedStacks.push_back(slots[i]);
			}
		}

		for (const auto& [slot, item] : mergedSlots)
		{
			m_itemDespawnSignals.erase(item->GetGuid());
		}

		if (!changedSlots.empty() || !changedStacks.empty())
		{
			// Moving an item inside the backpack changes no item field, so no signal would do this.
			MarkDirty();
		}

		for (const uint16 slot : changedSlots)
		{
			UpdateSlotContents(slot, GetItemAtSlot(slot));
		}

		for (const uint16 slot : changedStacks)
		{
			itemInstanceUpdated(GetItemAtSlot(slot), slot);
		}

		for (const auto& [slot, item] : mergedSlots)
		{
			itemInstanceDestroyed(item, slot);
		}

		return inventory_change_failure::Okay;
	}

	bool Inventory::IsOwnerAlive() const
	{
		return m_owner.IsAlive();
	}

	bool Inventory::IsOwnerInCombat() const
	{
		return m_owner.IsInCombat();
	}

	// ============================================================================
	// IItemFactoryContext Implementation
	// ============================================================================

	uint64 Inventory::GenerateItemId() const noexcept
	{
		auto *world = m_owner.GetWorldInstance();
		ASSERT(world);
		return world->GetItemIdGenerator().GenerateId();
	}

	uint64 Inventory::GetOwnerGuid() const noexcept
	{
		return m_owner.GetGuid();
	}

	const proto::Project &Inventory::GetProject() const noexcept
	{
		return m_owner.GetProject();
	}

	// ============================================================================
	// IEquipmentManagerContext Implementation
	// ============================================================================

	uint32 Inventory::GetLevel() const noexcept
	{
		return m_owner.GetLevel();
	}

	bool Inventory::HasProficiency(uint32 proficiencyId) const noexcept
	{
		return m_owner.HasProficiency(proficiencyId);
	}

	bool Inventory::CanDualWield() const noexcept
	{
		return m_owner.CanDualWield();
	}

	void Inventory::ApplyItemStats(const GameItemS &item, bool apply) noexcept
	{
		m_owner.ApplyItemStats(item, apply);
	}

	void Inventory::UpdateEquipmentVisual(uint8 equipSlot, uint32 entryId, uint64 creatorGuid) noexcept
	{
		m_owner.Set<uint32>(GetVisibleItemField(equipSlot), entryId);
		m_owner.Set<uint64>(GetVisibleItemCreatorField(equipSlot), creatorGuid);
	}

	void Inventory::HandleItemSetEffect(uint32 itemSetId, bool equipped) noexcept
	{
		if (equipped)
		{
			OnSetItemEquipped(itemSetId);
		}
		else
		{
			OnSetItemUnequipped(itemSetId);
		}
	}

	// ============================================================================
	// IBagManagerContext Implementation
	// ============================================================================

	void Inventory::NotifyItemUpdated(std::shared_ptr<GameItemS> item, uint16 slot) noexcept
	{
		itemInstanceUpdated(item, slot);
	}
}

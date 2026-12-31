// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "base/signal.h"
#include "game/item.h"
#include "base/linear_set.h"
#include "add_item_command.h"
#include "remove_item_command.h"
#include "swap_items_command.h"
#include "sort_inventory_command.h"
#include "inventory_command_factory.h"
#include "inventory_command_logger.h"
#include "item_validator.h"
#include "slot_manager.h"
#include "item_factory.h"
#include "equipment_manager.h"
#include "bag_manager.h"
#include "i_item_factory_context.h"
#include "i_equipment_manager_context.h"
#include "i_bag_manager_context.h"
#include "inventory_types.h"

#include <memory>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace io
{
	class Writer;
	class Reader;
}

namespace mmo
{
	class GameObjectS;

	namespace proto
	{
		class ItemEntry;
	}

	class GameBagS;
	class GameItemS;
	class GamePlayerS;
	class IInventoryRepository;

	/// Contains item data.
	struct ItemData
	{
		uint32 entry;
		uint16 slot;
		uint8 stackCount;
		uint64 creator;
		uint64 contained;
		uint16 durability;
		uint16 randomPropertyIndex;
		uint16 randomSuffixIndex;
		uint32 flags;

		ItemData()
			: entry(0), slot(0), stackCount(0), creator(0), contained(0), durability(0), randomPropertyIndex(0), randomSuffixIndex(0), flags(0)
		{
		}
	};

	io::Writer &operator<<(io::Writer &w, ItemData const &object);
	io::Reader &operator>>(io::Reader &r, ItemData &object);

	/// Represents a characters inventory and provides functionalities like
	/// adding and organizing items.
	/// Implements command pattern context interfaces for extensibility.
	class Inventory final
		: public IAddItemCommandContext,
		  public IRemoveItemCommandContext,
		  public ISwapItemsCommandContext,
		  public ISortInventoryCommandContext,
		  public ISlotManagerContext,
		  public IItemFactoryContext,
		  public IEquipmentManagerContext,
		  public IBagManagerContext
	{
		/// Test-only access to the private item bookkeeping (defined by the test suites that need it).
		friend struct InventoryTestAccess;
		friend io::Writer &operator<<(io::Writer &w, Inventory const &object);
		friend io::Reader &operator>>(io::Reader &r, Inventory &object);

	private:
		Inventory(const Inventory &Other) = delete;
		Inventory &operator=(const Inventory &Other) = delete;

	public:
		// NOTE: We provide shared_ptr<> because these signals could be used to collect changed items
		// and send a bundled package to the client, so these item instances may need to stay alive
		// until then.

		/// Fired when a new item instance was created.
		signal<void(std::shared_ptr<GameItemS>, uint16)> itemInstanceCreated;

		/// Fired when an item instance was updated (stack count changed for example).
		signal<void(std::shared_ptr<GameItemS>, uint16)> itemInstanceUpdated;

		/// Fired when an item instance is about to be destroyed.
		signal<void(std::shared_ptr<GameItemS>, uint16)> itemInstanceDestroyed;

	public:
		/// Initializes a new instance of the inventory class.
		/// @param owner The owner of this inventory.
		explicit Inventory(GamePlayerS &owner);

		/// Tries to add multiple items of the same entry to the inventory.
		/// @param entry The item template to be used for creating new items.
		/// @param amount The amount of items to create, has to be greater than 0.
		/// @param out_slots If not nullptr, a map, containing all slots and counters will be filled.
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure CreateItems(const proto::ItemEntry &entry, uint16 amount = 1, std::map<uint16, uint16> *out_addedBySlot = nullptr);

		/// Adds looted items. If the player wants that, they go into the realm bags as far as these take them (stacks with room first,
		/// then free slots), and the rest into the bags of the character. Otherwise the same as CreateItems.
		/// Either the whole amount is added or nothing.
		/// @param entry The item template to be used for creating new items.
		/// @param amount The amount of items to add, has to be greater than 0.
		/// @param out_addedBySlot If not nullptr, it is filled with the slots that were used and the amount added to each.
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure AddLoot(const proto::ItemEntry &entry, uint16 amount = 1, std::map<uint16, uint16> *out_addedBySlot = nullptr);

		/// Tries to remove multiple items of the same entry, from the bags first, then from the bank and
		/// from what is worn last. Either the whole amount is removed or nothing.
		/// @param entry The item template to delete.
		/// @param amount The amount of items to delete. If 0, ALL items of that entry are deleted.
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure RemoveItems(const proto::ItemEntry &entry, uint16 amount = 1);

		/// Tries to remove an item at a specified slot.
		/// @param absoluteSlot The item slot to delete from.
		/// @param stacks The number of stacks to remove. If 0, ALL stacks will be removed. Stacks are capped automatically,
		///               so that if stacks >= actual item stacks, simply all stacks will be removed as well.
		/// @param sold If set to true, the item will be moved to the list of buyback items.
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure RemoveItem(uint16 absoluteSlot, uint16 stacks = 0, bool sold = false);

		/// Gets the item that currently sits in the given buyback slot, if any.
		/// Buyback slots only exist for the duration of a world session and are never persisted.
		/// @param buyBackSlot Zero based buyback slot index (0 .. player_buy_back_slots::Count_ - 1).
		/// @returns The item instance, or nullptr if the slot is empty or the index is out of range.
		[[nodiscard]] std::shared_ptr<GameItemS> GetBuyBackItem(uint8 buyBackSlot) const;

		/// Gets the amount of money the owner has to pay to buy the item in the given buyback slot back.
		/// @param buyBackSlot Zero based buyback slot index (0 .. player_buy_back_slots::Count_ - 1).
		/// @returns The buyback price, or 0 if the slot is empty or the index is out of range.
		[[nodiscard]] uint32 GetBuyBackPrice(uint8 buyBackSlot) const;

		/// Moves the item in the given buyback slot back into the owner's inventory. The caller is
		/// responsible for charging the buyback price (see GetBuyBackPrice).
		/// @param buyBackSlot Zero based buyback slot index (0 .. player_buy_back_slots::Count_ - 1).
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure BuyBackItem(uint8 buyBackSlot);

		/// Tries to remove an item by it's guid. This is basically just a shortcut to findItemByGUID() and removeItem().
		/// @param guid The item guid.
		/// @param stacks The number of stacks to remove. If 0, ALL stacks will be removed. Stacks are capped automatically,
		///               so that if stacks >= actual item stacks, simply all stacks will be removed as well.
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure RemoveItemByGUID(uint64 guid, uint16 stacks = 0);

		/// Gives back an item that was removed but could not be handed over, for example by a mail that was refused.
		/// It returns to the slot it came from. This matters for an item out of a realm bag, because the character's
		/// own bags may be full. If the slot can no longer take it, it is stored like any new item, and an item out of
		/// a realm bag that finds no room there goes to any free realm bag slot. Either all of it returns or nothing.
		/// @param entry The item entry.
		/// @param amount The stack count, at most one full stack.
		/// @param absoluteSlot The slot the item was removed from.
		/// @returns game::inventory_change_failure::Okay if succeeded.
		InventoryChangeFailure RestoreItem(const proto::ItemEntry &entry, uint16 amount, uint16 absoluteSlot);

		/// Determines whether a slot is valid for the given item entry and this character.
		/// This also validates equipment slots and bags.
		/// @param slot The absolute slot index to check.
		/// @param entry The item prototype to check.
		/// @return game::inventory_change_failure::Okay if the slot is valid.
		InventoryChangeFailure IsValidSlot(uint16 slot, const proto::ItemEntry &entry) const override;

		/// Checks what only the item itself can tell: realm bags take no bound items and no quest items.
		/// @param slot The absolute slot index the item would enter.
		/// @param item The item to check.
		/// @return game::inventory_change_failure::Okay if the item may enter the slot.
		InventoryChangeFailure CanItemEnterSlot(uint16 slot, const GameItemS &item) const override;

		/// Determines whether the specified items can be stored.
		InventoryChangeFailure CanStoreItems(const proto::ItemEntry &entry, uint16 amount = 1) const;

		/// Determines whether all of the given items can be stored at the same time. Asking for
		/// each entry on its own is not enough, because the entries compete for the same empty
		/// slots: a successful answer here means none of the matching CreateItems calls can fail
		/// for lack of space.
		/// @param items The item entries (must not be null) and the amount of each to store.
		/// @returns game::inventory_change_failure::Okay if all of them fit.
		InventoryChangeFailure CanStoreItems(const std::vector<std::pair<const proto::ItemEntry *, uint16>> &items) const;

		/// Gets a reference of the owner of this inventory.
		GamePlayerS &GetOwner()
		{
			return m_owner;
		}

		/// Gets the total amount of a specific item in the inventory. This method uses a cache,
		/// so you don't need to worry about performance too much here.
		/// @param itemId The entry id of the searched item.
		/// @returns Number of items that the player has.
		uint16 GetItemCount(uint32 itemId) const noexcept override;

		/// Determines whether the player has an item in his inventory. This method is merely
		/// syntactic sugar, it simply checks if getItemCount(itemId) is greater that 0.
		/// @param itemid The entry id of the searched item.
		/// @returns true if the player has the item.
		bool HasItem(uint32 itemId) const
		{
			return GetItemCount(itemId) > 0;
		}

		/// Determines whether the character has equipped a quiver. This is useful because
		/// players can only equip one quiver at a time, so this check might be used at multiple
		/// locations.
	/// @returns true if the player has equipped a quiver.
	bool HasEquippedQuiver() const;

	/// Finds the slot a bag goes to if the player names none.
	/// @returns The first unlocked and empty bag slot of the character, never a realm bag slot, or nothing if there is none.
	std::optional<InventorySlot> FindFreeBagPackSlot() const;

	/// Gets the amount of free slots in the backpack and the equipped bags. The bank and the realm bags do not count.
	uint16 GetFreeSlotCount() const override;

	/// Finds the first free slot in the backpack and the equipped bags, 0 if there is none.
	uint16 FindEmptySlot() const override;

	/// Returns an item at a specified absolute slot.
	std::shared_ptr<GameItemS> GetItemAtSlot(uint16 absoluteSlot) const noexcept override;		/// Returns a bag at a specified absolute slot.
		std::shared_ptr<GameBagS> GetBagAtSlot(uint16 absolute_slot) const noexcept override;

		/// Returns the weapon at a specified slot.
		std::shared_ptr<GameItemS> GetWeaponByAttackType(WeaponAttack attackType, bool nonbroken, bool usable) const;

		/// Finds an item by it's guid.
		/// @param guid The GUID of the searched item.
		/// @param out_slot The absolute item slot will be stored there.
		/// @returns false if the item could not be found.
		bool FindItemByGUID(uint64 guid, uint16 &out_slot) const;

		/// Tries to repair all items in the players bags and also consumes money from the owner.
		/// @returns Repair cost that couldn't be consumed, so if this is greater than 0, there was an error.
		uint32 RepairAllItems();

		/// Tries to repair an item at the given slot and also consume money from the owner.
		/// @returns Repair cost that couldn't be consumed, so if this is greater than 0, there was an error.
		uint32 RepairItem(uint16 absoluteSlot);

		/// Applies or removes the stat contribution of every equipped item. ApplyItemStats gates on the
		/// owner's current proficiency, so a class switch removes all item stats while the old class's
		/// proficiencies still hold and re-applies them after they are pruned to the new class; only the
		/// items the new class can use end up contributing. Does not touch visuals or the Disabled flag.
		void ApplyAllEquippedItemStats(bool apply);

		/// Re-evaluates every equipped item against the owner's current usability (proficiency, level,
		/// dual-wield) and toggles its disabled state to match. Items that became unusable have their
		/// visual and item-set effects removed and are flagged item_flags::Disabled; items that became
		/// usable again have those restored. Stat contribution is handled by ApplyAllEquippedItemStats /
		/// the proficiency guard in GamePlayerS::ApplyItemStats, not here. Idempotent - safe to call
		/// after a class switch or on spawn once passive spells (and thus proficiencies) are active.
		void RevalidateEquippedItems();

	public:
		/// Adds a new realm data entry to the inventory. Note that this method should only be called
		/// on the realm, when the inventory is loaded from the database.
		void AddRealmData(const ItemData &data);

		/// Gets the inventory's realm data, if any. Should only be used on the realm when saving the
		/// inventory into the database.
		const std::vector<ItemData> &GetItemData() const { return m_realmData; }

		/// Constructs actual items from realm data and actually "spawns" the items objects.
		void ConstructFromRealmData(std::vector<GameObjectS *> &out_items);

	public:
		/// Sets the inventory repository for persistence operations.
		/// Should be called after construction on World Server.
		/// @param repository The repository to use for persistence.
		void SetRepository(IInventoryRepository *repository) noexcept;

		/// Saves current inventory state to the repository.
		/// Uses a transaction to ensure atomicity.
		/// @return True if save succeeded, false otherwise.
		bool SaveToRepository();

		/// Checks if inventory has unsaved changes.
		/// @return True if inventory needs saving.
		bool IsDirty() const noexcept;

		/// Marks inventory as dirty (needs saving). Besides local changes, the world server calls this
		/// when the realm reports that a sent snapshot failed to persist, so the next save resends it.
		void MarkDirty() noexcept;

	public:
		// IAddItemCommandContext / IRemoveItemCommandContext / ISwapItemsCommandContext implementations
		// Note: AddItemToSlot and GetItemAtSlot already exist in the class, we just mark them as override
		void AddItemToSlot(std::shared_ptr<GameItemS> item, uint16 slot) override;
		[[nodiscard]] ItemValidator &GetValidator() override;
		[[nodiscard]] SlotManager &GetSlotManager() override;
		void RemoveItemFromSlot(uint16 slot, uint16 stacks, bool sold) override;
		void SwapItemSlots(uint16 slot1, uint16 slot2) override;
		bool SplitStack(uint16 sourceSlot, uint16 destSlot, uint16 count) override;
		bool MergeStacks(uint16 sourceSlot, uint16 destSlot) override;
		InventoryChangeFailure SortCarriedItems() override;
		bool IsOwnerAlive() const override;
		bool IsOwnerInCombat() const override;

		/// Gets the command factory for creating inventory commands.
		/// @return Reference to the inventory command factory.
		[[nodiscard]] InventoryCommandFactory &GetCommandFactory() noexcept;
		[[nodiscard]] const InventoryCommandFactory &GetCommandFactory() const noexcept;

	public:
		// IItemFactoryContext implementations
		[[nodiscard]] uint64 GenerateItemId() const noexcept override;
		[[nodiscard]] uint64 GetOwnerGuid() const noexcept override;
		[[nodiscard]] const proto::Project &GetProject() const noexcept override;
		// GetBagAtSlot already implemented in ISlotManagerContext

		// IEquipmentManagerContext implementations
		[[nodiscard]] uint32 GetLevel() const noexcept override;
		[[nodiscard]] bool HasProficiency(uint32 proficiencyId) const noexcept override;
		[[nodiscard]] bool CanDualWield() const noexcept override;
		// GetItemAtSlot already implemented in ISlotManagerContext
		void ApplyItemStats(const GameItemS &item, bool apply) noexcept override;
		void UpdateEquipmentVisual(uint8 equipSlot, uint32 entryId, uint64 creatorGuid) noexcept override;
		void HandleItemSetEffect(uint32 itemSetId, bool equipped) noexcept override;

		// IBagManagerContext implementations
		// GetItemAtSlot and GetOwnerGuid already implemented above
		void NotifyItemUpdated(std::shared_ptr<GameItemS> item, uint16 slot) noexcept override;

	private:
		/// Parameters: Bag-ID, Start-Slot, End-Slot
		typedef std::function<bool(uint8, uint8, uint8)> BagCallbackFunc;

		/// Executes a callback function for the backpack and every bag the character carries. Realm bags are left out.
		void ForEachBag(const BagCallbackFunc &callback) const;

		/// Stacks up and sorts the items lying in the given slots among these slots. Nothing enters or leaves them.
		/// @param slots Absolute slots, in the order they are filled.
		/// @returns inventory_change_failure::Okay on success. On failure nothing was changed.
		InventoryChangeFailure SortSlots(const std::vector<uint16>& slots);

		/// Fired when an item despawns (this signal is used to force item removal, currently used
		/// when lootable item no longer has loot).
		void OnItemDespawned(GameObjectS &object);

		void OnSetItemEquipped(uint32 set);

		void OnSetItemUnequipped(uint32 set);

	private:
		GamePlayerS &m_owner;

		/// Stores the actual item instances by slot.
		std::map<uint16, std::shared_ptr<GameItemS>> m_itemsBySlot;

		/// Used to cache count of items. This is needed to performantly check for total amount
		/// of items in some checks (so we don't have to iterate through the whole inventory).
		std::map<uint32, uint16> m_itemCounter;

		/// This is needed for serialization/deserialization, as item instances are generated only
		/// on the world node. If m_realmData is not empty on initialization time, the item instances
		/// will be created and this map will be cleared.
		std::vector<ItemData> m_realmData;

		std::map<uint64, scoped_connection> m_itemDespawnSignals;

		std::map<uint32, uint8> m_setItems;

		scoped_connection_container m_inventoryConnections;

		/// The next buyback slot to be used.
		uint8 m_nextBuyBackSlot;

		/// Repository for inventory persistence (nullable, World Server only).
		IInventoryRepository *m_repository;

		/// Tracks whether inventory has unsaved changes.
		bool m_isDirty;

		/// Command infrastructure for extensible operations
		std::unique_ptr<ItemValidator> m_validator;
		std::unique_ptr<SlotManager> m_slotManager;
		std::unique_ptr<InventoryCommandFactory> m_commandFactory;
		std::unique_ptr<InventoryCommandLogger> m_commandLogger;

		/// Domain services for inventory operations
		std::unique_ptr<ItemFactory> m_itemFactory;
		std::unique_ptr<EquipmentManager> m_equipmentManager;
		std::unique_ptr<BagManager> m_bagManager;

		/// Helper structure for organizing slot information during item creation
		struct ItemSlotInfo
		{
			LinearSet<uint16> emptySlots;
			LinearSet<uint16> usedCapableSlots;
			uint16 availableStacks = 0;
		};

		/// Checks only whether the player may own that many more of an item, not whether there is room.
		InventoryChangeFailure ValidateCarryLimit(const proto::ItemEntry &entry, uint16 amount) const;

		/// Puts an amount into slots found before, on stacks first. There has to be room for all of it.
		InventoryChangeFailure PlaceItems(const proto::ItemEntry &entry, uint16 amount, const ItemSlotInfo &slotInfo, std::map<uint16, uint16> *out_addedBySlot);

		/// Helper method to validate item count limits and room in the bags of the character
		InventoryChangeFailure ValidateItemLimits(const proto::ItemEntry &entry, uint16 amount) const;

		/// Helper method to find available slots for item creation
		InventoryChangeFailure FindAvailableSlots(const proto::ItemEntry &entry, uint16 amount, ItemSlotInfo &slotInfo) const;

		/// Helper method to add items to existing stacks
		uint16 AddToExistingStacks(const proto::ItemEntry &entry, uint16 amount, const LinearSet<uint16> &usedCapableSlots, std::map<uint16, uint16> *out_addedBySlot);

		/// Helper method to update item stack and notify systems
		void UpdateItemStack(const proto::ItemEntry &entry, std::shared_ptr<GameItemS> item, uint16 slot, uint16 added, std::map<uint16, uint16> *out_addedBySlot);

		/// Helper method to notify about slot updates
		void NotifySlotUpdate(uint16 slot);

		/// Helper method to create new item instances
		uint16 CreateNewItems(const proto::ItemEntry &entry, uint16 amount, const LinearSet<uint16> &emptySlots, std::map<uint16, uint16> *out_addedBySlot);

		/// Helper method to create a single item instance
		std::shared_ptr<GameItemS> CreateSingleItem(const proto::ItemEntry &entry, uint16 slot);

		/// Helper method to update player fields when adding a new item
		void UpdatePlayerFieldsForNewItem(std::shared_ptr<GameItemS> item, uint16 slot);

		/// Helper method to update equipment visuals
		void UpdateEquipmentVisuals(std::shared_ptr<GameItemS> item, uint8 subslot);

		/// Helper method to update bag slot
		void UpdateBagSlot(std::shared_ptr<GameItemS> item, uint8 bag, uint8 subslot);

		/// Helper method to validate swap prerequisites
		InventoryChangeFailure ValidateSwapPrerequisites(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB);

		/// Helper method to check if two items can be merged
		bool CanMergeItems(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem) const;

		/// Drops an item whose stack was merged into another one. The player still owns as much as
		/// before, so neither the item counter nor quest progress changes.
		void RemoveItemFromSlot(uint16 slot);

		/// Helper method to perform the actual item swap
		/// Automatically moves offhand items to inventory when equipping 2-handed weapons
		void PerformItemSwap(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB);

		/// Helper method to update slot contents
		void UpdateSlotContents(uint16 slot, std::shared_ptr<GameItemS> item);

		/// Helper method to apply swap effects (stats, visuals, bonding)
		void ApplySwapEffects(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB);

		/// Helper method to apply equipment effects
		void ApplyEquipmentEffects(std::shared_ptr<GameItemS> srcItem, std::shared_ptr<GameItemS> dstItem, uint16 slotA, uint16 slotB);

		/// Helper method to handle item set effects
		void HandleItemSetEffects(std::shared_ptr<GameItemS> item, bool equipped);

		/// Helper method to cleanup equipment when removing an item
		void CleanupRemovedEquipment(std::shared_ptr<GameItemS> item, uint16 absoluteSlot);

		/// Helper method to find or create a buyback slot
		uint16 FindOrCreateBuybackSlot();

		/// Lists every slot RemoveItems may take items of an entry from: first what is carried, then the
		/// realm bags, then the bank, then what is worn and the bags in use. Buyback slots and bags that still hold something are left out.
		/// @param itemId The item entry to look for.
		/// @returns The absolute slots in the order in which items are taken.
		[[nodiscard]] std::vector<uint16> GetRemovableSlots(uint32 itemId) const;

		/// Helper method to validate bag is empty
		InventoryChangeFailure ValidateBagEmpty(std::shared_ptr<GameItemS> item) const;

		/// Helper method to update item's contained GUID if needed
		void UpdateItemContained(std::shared_ptr<GameItemS> item, uint64 containerGuid, uint16 slot);
	};

	/// Serializes this inventory.
	io::Writer &operator<<(io::Writer &w, Inventory const &object);
	/// Deserializes this inventory.
	io::Reader &operator>>(io::Reader &r, Inventory &object);
}
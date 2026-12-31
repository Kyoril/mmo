#pragma once

#include "base/typedefs.h"
#include "attribute.h"

#include <array>

namespace io
{
	class Writer;
	class Reader;
}

namespace mmo
{
	namespace item_quality
	{
		enum Type
		{
			Poor,
			Common,
			Uncommon,
			Rare,
			Epic,
			Legendary,

			Count_
		};
	}

	typedef item_quality::Type ItemQuality;

	namespace inventory_type
	{
		enum Type
		{
			NonEquip,

			Head,

			Neck,

			Shoulders,
			Body,
			Chest,
			Waist,
			Legs,
			Feet,
			Wrists,
			Hands,
			Finger,
			Trinket,
			Weapon,
			Shield,
			Ranged,
			Cloak,
			TwoHandedWeapon,
			Bag,
			Tabard,
			Robe,
			MainHandWeapon,
			OffHandWeapon,
			Holdable,
			Ammo,
			Thrown,
			RangedRight,
			Quiver,
			Relic,
			/// Worn in the glider slot (player_glider_slots::Slot); lets the wearer glide.
			Glider,

			Count_
		};
	}

	typedef inventory_type::Type InventoryType;

	/// Id of the item class of quest items (item_classes in the game data).
	inline constexpr uint32 QuestItemClass = 9;


	namespace inventory_change_failure
	{
		enum Enum
		{
			Okay = 0,
			CantEquipLevel = 1,
			CantEquipSkill = 2,
			ItemDoesNotGoToSlot = 3,
			BagFull = 4,
			NonEmptyBagOverOtherBag = 5,
			CantTradeEquipBags = 6,
			OnlyAmmoCanGoHere = 7,
			NoRequiredProficiency = 8,
			NoEquipmentSlotAvailable = 9,
			YouCanNeverUseThatItem = 10,
			YouCanNeverUseThatItem2 = 11,
			NoEquipmentSlotAvailable2 = 12,
			CantEquipWithTwoHanded = 13,
			CantDualWield = 14,
			ItemDoesntGoIntoBag = 15,
			ItemDoesntGoIntoBag2 = 16,
			CantCarryMoreOfThis = 17,
			NoEquipmentSlotAvailable3 = 18,
			ItemCantStack = 19,
			ItemCantBeEquipped = 20,
			ItemsCantBeSwapped = 21,
			SlotIsEmpty = 22,
			ItemNotFound = 23,
			CantDropSoulbound = 24,
			OutOfRange = 25,
			TriedToSplitMoreThanCount = 26,
			CouldntSplitItems = 27,
			MissingReagent = 28,
			NotEnoughMoney = 29,
			NotABag = 30,
			CanOnlyDoWithEmptyBags = 31,
			DontOwnThatItem = 32,
			CanEquipOnlyOneQuiver = 33,
			MustPurchaseThatBagSlot = 34,
			TooFarAwayFromBank = 35,
			ItemLocked = 36,
			YouAreStunned = 37,
			YouAreDead = 38,
			CantDoRightNow = 39,
			InternalBagError = 40,
			CanEquipOnlyOneQuiver2 = 41,
			CanEquipOnlyOneAmmoPouch = 42,
			StackableCantBeWrapped = 43,
			EquippedCantBeWrapped = 44,
			WrappedCantBeWrapped = 45,
			BoundCantBeWrapped = 46,
			UniqueCantBeWrapped = 47,
			BagsCantBeWrapped = 48,
			AlreadyLooted = 49,
			InventoryFull = 50,
			BankFull = 51,
			ItemIsCurrentlySoldOut = 52,
			BagFull3 = 53,
			ItemNotFound2 = 54,
			ItemCantStack2 = 55,
			BagFull4 = 56,
			ItemSoldOut = 57,
			ObjectIsBusy = 58,
			None = 59,
			NotInCombat = 60,
			NotWhileDisarmed = 61,
			BagFull6 = 62,
			CantEquipBank = 63,
			CantEquipReputation = 64,
			TooManySpecialBags = 65,
			CantLootThatNow = 66,
			ItemUniqueEquippable = 67,
			VendorMissingTurnIns = 68,
			NotEnoughHonorPoints = 69,
			NotEnoughArenaPoints = 70,
			ItemMaxCountSocketed = 71,
			MailBoundItem = 72,
			NoSplitWhileProspecting = 73,
			ItemMaxCountEquippedSocketed = 75,
			ItemUniqueEquippableSocketed = 76,
			TooMuchGold = 77,
			NotDuringArenaMatch = 78,
			CannotTradeThat = 79,
			PersonalArenaRatingTooLow = 80,
			/// Realm bags are shared by all characters of an account, so nothing bound goes in.
			BoundItemInRealmBag = 81,
			QuestItemInRealmBag = 82,

			Count_
		};
	}

	typedef inventory_change_failure::Enum InventoryChangeFailure;


	namespace weapon_attack
	{
		enum Type
		{
			BaseAttack = 0,
			OffhandAttack = 1,
			RangedAttack = 2
		};
	}

	typedef weapon_attack::Type WeaponAttack;


	namespace player_item_slots
	{
		enum Enum
		{
			Start = 0,
			End = 118,

			Count_ = (End - Start)
		};
	};

	typedef player_item_slots::Enum PlayerItemSlots;

	namespace player_equipment_slots
	{
		enum Enum
		{
			Start = 0,

			Head = 0,
			Neck = 1,
			Shoulders = 2,
			Body = 3,
			Chest = 4,
			Waist = 5,
			Legs = 6,
			Feet = 7,
			Wrists = 8,
			Hands = 9,
			Finger1 = 10,
			Finger2 = 11,
			Trinket1 = 12,
			Trinket2 = 13,
			Back = 14,
			Mainhand = 15,
			Offhand = 16,
			Ranged = 17,
			Tabard = 18,

			End = 19,
			Count_ = (End - Start)
		};
	}

	typedef player_equipment_slots::Enum PlayerEquipmentSlots;

	/// Resolves an inventory type name as returned by ItemInfo::GetItemInventoryTypeName.
	/// @param name The inventory type name, e.g. "HEAD". May be nullptr.
	/// @returns The inventory type, or inventory_type::NonEquip if the name is unknown.
	inventory_type::Type GetInventoryTypeByName(const char* name);

	/// Gets an equipment slot an item of the given inventory type can be worn in, used to find
	/// the equipped item to compare it against. Rings, trinkets and one-handed weapons fit into
	/// two slots, everything else into at most one.
	/// @param type The inventory type of the item.
	/// @param index Zero-based index of the candidate slot.
	/// @returns The player_equipment_slots value, or -1 if there is no slot at this index.
	int32 GetComparisonEquipmentSlot(inventory_type::Type type, uint32 index);

	namespace player_inventory_slots
	{
		enum Enum
		{
			Bag_0 = 255,
			Start = 19,
			End = 23,

			Count_ = (End - Start)
		};
	}

	typedef player_inventory_slots::Enum PlayerInventorySlots;

	namespace player_inventory_pack_slots
	{
		enum Enum
		{
			Start = 23,
			End = 39,

			Count_ = (End - Start)
		};
	}

	typedef player_inventory_pack_slots::Enum PlayerInventoryPackSlots;

	namespace player_bank_item_slots
	{
		enum Enum
		{
			Start = 39,
			End = 67,

			Count_ = (End - Start)
		};
	}

	typedef player_bank_item_slots::Enum PlayerBankItemSlots;

	namespace player_bank_bag_slots
	{
		enum Enum
		{
			Start = 67,
			End = 74,

			Count_ = (End - Start)
		};
	}

	typedef player_bank_bag_slots::Enum PlayerBankBagSlots;

	namespace player_buy_back_slots
	{
		enum Enum
		{
			Start = 74,
			End = 86,

			Count_ = (End - Start)
		};
	}

	typedef player_buy_back_slots::Enum PlayerBuyBackSlots;

	/// The glider slot: an equipment slot of bag 255 that follows the buyback range instead of
	/// the other equipment slots, so adding it moved no existing slot (bags, pack, bank and buyback
	/// keep their numbers, and so do the inventory rows in the realm database).
	namespace player_glider_slots
	{
		enum Enum
		{
			Slot = player_buy_back_slots::End
		};
	}

	/// Whether a slot of bag 255 is the glider slot.
	constexpr bool IsGliderSlot(const uint8 subslot)
	{
		return subslot == player_glider_slots::Slot;
	}

	/// The bag slots 5 to 8 of a character, which have to be unlocked one after the other. Like the glider
	/// slot they follow everything else, so that no existing slot number moved.
	namespace player_extra_bag_slots
	{
		enum Enum
		{
			Start = 87,
			End = 91,

			Count_ = (End - Start)
		};
	}

	typedef player_extra_bag_slots::Enum PlayerExtraBagSlots;

	/// The realm bag slots, which have to be unlocked one after the other. The bags in them and their
	/// content belong to all characters of the account on this realm.
	namespace player_realm_bag_slots
	{
		enum Enum
		{
			Start = 91,
			End = 95,

			Count_ = (End - Start)
		};
	}

	typedef player_realm_bag_slots::Enum PlayerRealmBagSlots;

	/// All slots of bag 255 for the bags a character carries, in the order they are filled. Realm bags are not
	/// among them, because nothing is stored there by itself.
	inline constexpr std::array<uint8, player_inventory_slots::Count_ + player_extra_bag_slots::Count_> CarriedBagSlots =
	{
		player_inventory_slots::Start + 0,
		player_inventory_slots::Start + 1,
		player_inventory_slots::Start + 2,
		player_inventory_slots::Start + 3,
		player_extra_bag_slots::Start + 0,
		player_extra_bag_slots::Start + 1,
		player_extra_bag_slots::Start + 2,
		player_extra_bag_slots::Start + 3
	};

	namespace item_binding
	{
		enum Type
		{
			/// No binding at all
			NoBinding,

			/// Bound when picked up
			BindWhenPickedUp,

			/// Bound when equipped
			BindWhenEquipped,

			/// Bound when used
			BindWhenUsed
		};
	}

	typedef item_binding::Type ItemBinding;

	namespace item_flags
	{
		enum Type
		{
			/// The item is bound to a player character.
			Bound = 0x00000001,

			/// This is a conjured item, which means that it will be destroyed after being logged
			/// out more than 15 minutes.
			Conjured = 0x00000002,

			/// This item contains items (not a bag!)
			Openable = 0x00000004,

			/// The item is wrapped
			Wrapped = 0x00000008,

			/// ?
			Wrapper = 0x00000200,

			/// Indicates that this item is lootable by the whole party (one drop for every valid member)
			PartyLoot = 0x00000800,

			/// Item can only be equipped once (weapons / rings)
			UniqueEquipped = 0x00001000,

			/// Runtime-only flag: the item is equipped but currently unusable by the active class
			/// (lost weapon/armor proficiency or dual-wield on a class switch). It contributes no
			/// stats and shows no visual, and the client renders it as disabled. This is never a
			/// static entry flag and is stripped on load so it is recomputed from the live class.
			Disabled = 0x40000000,
		};
	}

	typedef item_flags::Type ItemFlags;


	namespace item_stat
	{
		enum Type
		{
			Mana,
			Health,

			// 2 - 6 were the five hard-coded attributes (Agility, Strength, Intellect, Spirit, Stamina),
			// 7 - 31 were combat ratings the server never applied. All are retired: attribute stats
			// use AttributeStart + attribute id. Do not reuse these numbers.

			/// Glide stats (percent), applied only by the item in the glider slot (see game/glide_stats.h).
			/// Faster horizontal glide speed.
			GlideSpeed = 32,
			/// Faster turning of the glide direction.
			GlideAgility = 33,
			/// Slower sinking while gliding.
			GlideLift = 34,
			/// Less Vigor drained while gliding.
			GlideEndurance = 35,

			/// First attribute stat: AttributeStart + attribute id increases that attribute
			/// (attribute ids are below MaxAttributes, see game/attribute.h).
			AttributeStart = 64
		};

		/// Gets the item stat type that increases the given attribute.
		inline uint32 FromAttribute(const uint32 attributeId)
		{
			return AttributeStart + attributeId;
		}

		/// Gets the attribute id an item stat type increases, or -1 if it is no attribute stat.
		inline int32 ToAttribute(const uint32 statType)
		{
			return statType >= AttributeStart && statType < AttributeStart + MaxAttributes ? static_cast<int32>(statType - AttributeStart) : -1;
		}
	}

	typedef item_stat::Type ItemStat;

	namespace item_spell_trigger
	{
		enum Type
		{
			OnUse,
			OnEquip,
			OnHitChance,

			Count_,
		};
	}

	typedef item_spell_trigger::Type ItemSpellTrigger;

	namespace loot_slot_type
	{
		enum Type
		{
			/// Player can loot the item.
			AllowLoot = 0,
			/// Roll is ongoing. Player cannot loot.
			RollOngoing = 1,
			/// Item can only be distributed by group loot master.
			Master = 2,
			/// Item is shown in red. Player cannot loot.
			Locked = 3,
			/// Ignore binding confirmation and etc., for single player looting.
			Owner = 4
		};
	}

	struct ItemStats
	{
		uint8 type;
		uint32 value;
	};

	struct ItemDamage
	{
		int8 type;
		float min;
		float max;
	};

	struct ItemSpell
	{
		uint32 spellId;
		uint8 triggertype;
	};

	struct ItemSocket
	{
		uint32 color;
		uint32 content;
	};

	struct ItemInfo
	{
		uint64 id;
		String name;
		String description;
		uint32 itemClass;
		uint32 itemSubclass;
		uint32 inventoryType;
		uint32 displayId;
		uint32 quality;
		uint32 flags;
		uint32 buyCount;
		uint32 buyPrice;
		uint32 sellPrice;
		int32 allowedClasses;
		int32 allowedRaces;
		uint32 itemlevel;
		uint32 requiredlevel;
		uint32 requiredskill;
		uint32 requiredskillrank;
		uint32 requiredspell;
		uint32 requiredhonorrank;
		uint32 requiredcityrank;
		uint32 requiredrep;
		uint32 requiredreprank;
		uint32 maxcount;
		uint32 maxstack;
		uint32 containerslots;
		ItemStats stats[10];
		ItemDamage damage;
		uint32 attackTime;
		uint32 armor;
		uint32 resistance[6];
		uint32 ammotype;
		ItemSpell spells[5];
		uint32 bonding;
		uint32 lockid;
		uint32 sheath;
		uint32 randomproperty;
		uint32 randomsuffix;
		uint32 block;
		uint32 itemset;
		uint32 maxdurability;
		uint32 area;
		int32 map;
		int32 bagfamily;
		int32 material;
		int32 totemcategory;
		ItemSocket sockets[3];
		uint32 socketbonus;
		uint32 gemproperties;
		uint32 disenchantskillval;
		uint32 foodtype;
		uint32 duration;
		uint32 extraflags;
		uint32 startquestid;
		float rangedrangepercent;
		uint32 skill;
		uint32 requiredProficiency;

		const char* GetItemClassName() const;

		const char* GetItemSubClassName() const;

		uint32 GetProficiency() const;

		const char* GetItemInventoryTypeName() const;

		const char* GetIcon() const;

		/// Gets the minimum weapon damage, rounded down to a whole number. The tooltip renders
		/// the damage range with an integer format, so this matches ItemHandle::GetMinDamage.
		int32 GetMinDamage() const;

		/// Gets the maximum weapon damage, rounded down to a whole number.
		int32 GetMaxDamage() const;

		float GetAttackSpeed() const;

		float GetDps() const;

		/// Gets the localization key of a non-attribute stat (e.g. "MANA"), or nullptr for attribute
		/// stats and unused slots. Attribute stats are named via GetStatAttribute.
		const char* GetStatType(int32 index) const;

		/// Gets the attribute id the stat at the given index increases, or -1 if it is no attribute stat.
		int32 GetStatAttribute(int32 index) const;

		int32 GetStatValue(int32 index) const;

		uint32 GetSpellId(int32 index) const;

		const char* GetSpellTriggerType(int32 index) const;
	};

	io::Writer& operator<<(io::Writer& writer, const ItemInfo& itemInfo);
	io::Reader& operator>>(io::Reader& reader, ItemInfo& outItemInfo);
}
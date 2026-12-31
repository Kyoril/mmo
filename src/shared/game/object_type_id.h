#pragma once

#include "attribute.h"
#include "item.h"
#include "quest.h"

namespace mmo
{
	namespace game_world_object_type
	{
		enum Type
		{
			Chest = 0,

			Door,

			/// Using this object opens the players mailbox.
			Mailbox,

			/// Generic quest interactable ("goober"): using it grants quest object-use credit for
			/// matching quest requirements and fires the object's OnInteraction triggers. Used for
			/// objectives like "burn the remains" or "deactivate the crystal".
			QuestObject,

			// TODO: Add additional types here

			Count_,
		};
	}

	typedef game_world_object_type::Type GameWorldObjectType;

	namespace unit_flags
	{
		enum Type
		{
			None = 0x00000000,

			InCombat = 0x00000001,

			Lootable = 0x00000002,

			Looting = 0x00000004,

			Attacking = 0x00000008,

			/// Unit is immune to all damage.
			Immune = 0x00000010,

			/// Unit cannot be targeted or attacked.
			NotAttackable = 0x00000020,

			/// The player behind this unit watches a cutscene: the character stands where it is, takes
			/// no damage and is ignored by creatures until the cutscene is over.
			InCutscene = 0x00000040,

			/// The creature's level is displayed with an elite crest.
			Elite = 0x00000080,
		};
	}

	namespace npc_flags
	{
		enum Type
		{
			None = 0x00000000,

			/// This npc wants to talk.
			Gossip = 0x00000001,

			/// This npc has a quest to accept or turn in.
			QuestGiver = 0x00000002,

			/// This npc is a trainer.
			Trainer = 0x00000004,

			/// This npc is a class trainer.
			TrainerClass = 0x00000008,

			/// This npc is a profession trainer.
			TrainerProfession = 0x00000010,

			/// This npc is a vendor.
			Vendor = 0x00000020,

			/// This npc offers repair services.
			Repair = 0x00000040,

			/// This npc is an inn keeper and offers inn services such as setting the bind location to return to.
			InnKeeper = 0x00000080,

			/// This npc is a banker and offers access to the players bank.
			Banker = 0x00000100,
		};
	}

	namespace unit_stand_state
	{
		enum Type
		{
			Stand = 0,

			Sit,

			Sleep,

			Dead,

			Kneel,

			Count_
		};
	}

	namespace object_update_flags
	{
		enum Type
		{
			None = 0,

			HasMovementInfo = 1 << 0,

			/// Creation blocks only: the object was just added to the world (summoned, respawned,
			/// entered the instance) rather than coming into the client's sight. The client may play
			/// a unit's spawn effect.
			Spawned = 1 << 1,
		};
	}

	namespace game_world_object_flags
	{
		enum Type
		{
			None = 0,

			InUse = 1 << 0,

			Locked = 1 << 1,

			NotInteractable = 1 << 2
		};
	}

	// Enumerates available object type ids.
	enum class ObjectTypeId
	{
		/// Default type. Generic object.
		Object = 0,

		/// The object is an item.
		Item = 1,

		/// An item container object.
		Container = 2,

		/// A living unit with health etc.
		Unit = 3,

		/// A player character, which is also a unit.
		Player = 4,

		/// A dynamic object which is temporarily spawned.
		DynamicObject = 5,

		/// A player corpse.
		Corpse = 6
	};

	
	// Enumerates available object fields. Who is sent which unit and player field is declared in
	// field_visibility.h: a new field needs an entry there.
	namespace object_fields
	{
		enum ObjectFields
		{
			/// @brief 64 bit object guid.
			Guid = 0,
			/// @brief 32 bit object id
			Type = 2,
			/// @brief 32 bit object entry
			Entry = 3,
			/// @brief 32 bit object scale
			Scale = 4,
			/// @brief 64 bit object guid
			Owner = 5,

			/// @brief Number of object fields
			ObjectFieldCount = Owner + 2,
		};

		enum UnitFields
		{
			/// @brief 32 bit object field
			Level = ObjectFieldCount,

			Bytes,

			FactionTemplate,
			DisplayId,

			/// @brief 32 bit unit flags
			Flags,

			/// @brief 32 bit object field
			MaxHealth,
			/// @brief 32 bit object field
			Health,

			/// @brief 32 bit object field
			Mana,
			/// @brief 32 bit object field
			Rage,
			/// @brief 32 bit object field
			Energy,

			/// @brief 32 bit object field
			MaxMana,
			/// @brief 32 bit object field
			MaxRage,
			/// @brief 32 bit object field
			MaxEnergy,

			/// @brief 32 bit object field
			PowerType,

			/// @brief MaxAttributes 32 bit fields: total value of every attribute, indexed by attribute id.
			Stat,

			/// @brief MaxAttributes 32 bit fields: positive modifiers of every attribute, indexed by attribute id.
			PosStat = Stat + MaxAttributes,

			/// @brief MaxAttributes 32 bit fields: negative modifiers of every attribute, indexed by attribute id.
			NegStat = PosStat + MaxAttributes,

			Armor = NegStat + MaxAttributes,

			PosStatArmor,
			NegStatArmor,

			AttackPower,

			/// @brief 64 bit object guid
			TargetUnit,

			/// @brief 32 bit time
			BaseAttackTime = TargetUnit + 2,

			/// @brief 32 bit time
			MinDamage,
			MaxDamage,

			NpcFlags,
			StandState,

			/// @brief 32 bit mount display id for mounted state.
			MountDisplayId,

			/// @brief 32 bit virtual equipment display id for slot 0.
			VirtualItem0,

			/// @brief 32 bit virtual equipment display id for slot 1.
			VirtualItem1,

			/// @brief 32 bit virtual equipment display id for slot 2.
			VirtualItem2,

			/// @brief 32 bit emote entry id of the active mood (face pose), 0 = none.
			MoodEmote,

			/// @brief 32 bit emote entry id of the selected special idle pose variant, 0 = default.
			IdlePoseEmote,

			/// @brief 32 bit emote entry id of the selected sitting pose variant, 0 = default.
			SitPoseEmote,

			/// @brief 32 bit emote entry id of the selected sleeping pose variant, 0 = default.
			SleepPoseEmote,

			/// @brief float flat spell power added to damaging spell effects.
			SpellDamage,

			/// @brief float flat healing power added to healing spell effects.
			SpellHealing,

			/// @brief float chance in percent for a spell to critically hit.
			SpellCritChance,

			/// @brief float chance in percent for a melee attack to critically hit.
			MeleeCritChance,

			/// @brief float amount of mana restored every five seconds while regenerating.
			ManaRegen,

			/// @brief float amount of mana restored every five seconds while casting, i.e.
			///	within five seconds after mana was spent.
			ManaRegenCasting,

			/// @brief float health regenerated every five seconds right now (0 in combat unless
			///	in_combat_health_regen_percent says otherwise). Clients extrapolate health with it.
			HealthRegen,

			/// @brief 3 floats (mana, rage, energy): power regenerated every five seconds right now.
			///	Mana switches to its casting rate within the five second rule window, rage decays
			///	(negative) out of combat. Clients extrapolate power with these.
			PowerRegen,

			/// @brief float factor attack speed effects apply to the swing rate (1 = none, 1.3 = swings
			///	30% faster). Clients play attack swing animations at this speed.
			AttackSpeedMultiplier = PowerRegen + 3,

			UnitFieldCount,
		};

#define VISIBLE_ITEM_FIELDS(index, offset) \
	VisibleItem##index##_CREATOR = offset, \
	VisibleItem##index##_0 = VisibleItem##index##_CREATOR + 2, \
	VisibleItem##index##_PROPERTIES = VisibleItem##index##_0 + 12

#define VISIBLE_ITEM_FIELDS_NEXT(index, prev) \
	VisibleItem##index##_CREATOR = VisibleItem##prev##_PROPERTIES + 1, \
	VisibleItem##index##_0 = VisibleItem##index##_CREATOR + 2, \
	VisibleItem##index##_PROPERTIES = VisibleItem##index##_0 + 12

		enum PlayerFields
		{
			Xp = UnitFieldCount,

			NextLevelXp,

			MaxLevel,

			Class,

			Race,

			CharacterBytes,

			Money,

			Guild,

			AvailableAttributePoints = Guild + 2,

			/// @brief AttributePointCostFieldCount 32 bit fields: cost of the next point of every attribute,
			///	one byte per attribute id (attribute i lives in field i / 4 at bit (i % 4) * 8).
			AttributePointCost,

			/// @brief AttributePointCostFieldCount 32 bit fields: points the player assigned to every
			///	attribute, packed like AttributePointCost and capped at 255.
			AttributePointsAssigned = AttributePointCost + AttributePointCostFieldCount,

			TalentPoints = AttributePointsAssigned + AttributePointCostFieldCount,

			// Visible item fields
			VISIBLE_ITEM_FIELDS(1, TalentPoints + 1),
			VISIBLE_ITEM_FIELDS_NEXT(2, 1),
			VISIBLE_ITEM_FIELDS_NEXT(3, 2),
			VISIBLE_ITEM_FIELDS_NEXT(4, 3),
			VISIBLE_ITEM_FIELDS_NEXT(5, 4),
			VISIBLE_ITEM_FIELDS_NEXT(6, 5),
			VISIBLE_ITEM_FIELDS_NEXT(7, 6),
			VISIBLE_ITEM_FIELDS_NEXT(8, 7),
			VISIBLE_ITEM_FIELDS_NEXT(9, 8),
			VISIBLE_ITEM_FIELDS_NEXT(10, 9),
			VISIBLE_ITEM_FIELDS_NEXT(11, 10),
			VISIBLE_ITEM_FIELDS_NEXT(12, 11),
			VISIBLE_ITEM_FIELDS_NEXT(13, 12),
			VISIBLE_ITEM_FIELDS_NEXT(14, 13),
			VISIBLE_ITEM_FIELDS_NEXT(15, 14),
			VISIBLE_ITEM_FIELDS_NEXT(16, 15),
			VISIBLE_ITEM_FIELDS_NEXT(17, 16),
			VISIBLE_ITEM_FIELDS_NEXT(18, 17),
			VISIBLE_ITEM_FIELDS_NEXT(19, 18),

			// Each of the beneath fields contains a uint64 value (so 2 fields actually) with an item object guid or 0 if no item is located at the given slot!

			// 23 equippable slots (19 visible + 4 bags)
			InvSlotHead = VisibleItem19_PROPERTIES + 1,

			// 16 backpack slots
			PackSlot_1 = InvSlotHead + (player_inventory_pack_slots::Start) * 2,

			// 28 bank slots
			BankSlot_1 = PackSlot_1 + (player_inventory_pack_slots::End - player_inventory_pack_slots::Start) * 2,

			BankBagSlot_1 = BankSlot_1 + 56,
			VendorBuybackSlot_1 = BankBagSlot_1 + 14,
			BuybackPrice_1 = VendorBuybackSlot_1 + 12,
			BuybackTimestamp_1 = BuybackPrice_1 + 12,

			// Questlog
			QuestLogSlot_1 = BuybackTimestamp_1 + 12,

			/// @brief 32 bit number of purchased bank bag slots
			BankBagSlotCount = QuestLogSlot_1 + (sizeof(QuestField) / sizeof(uint32)) * MaxQuestLogSize,

			/// @brief float current vigor, the resource spent by dashing and gliding (one uint32 slot).
			Vigor,

			/// @brief float maximum vigor (one uint32 slot).
			MaxVigor,

			/// @brief 64 bit guid of the item in the glider slot (player_glider_slots::Slot). The
			///	glider slot follows the buyback range, so its fields follow everything else.
			GliderSlot,

			/// @brief Visible glider, laid out like one VisibleItem block (creator guid, entry, properties).
			VisibleGlider_CREATOR = GliderSlot + 2,
			VisibleGlider_0 = VisibleGlider_CREATOR + 2,
			VisibleGlider_PROPERTIES = VisibleGlider_0 + 12,

			/// @brief float breath left in seconds, as of the last change of the rate (one uint32 slot).
			Breath = VisibleGlider_PROPERTIES + 1,

			/// @brief float maximum breath in seconds, 0 while the character does not need to breathe (one uint32 slot).
			MaxBreath,

			/// @brief float change of the breath per second, negative under water (one uint32 slot).
			BreathRate,

			/// @brief 64 bit guids of the bags in the additional bag slots (player_extra_bag_slots).
			ExtraBagSlot_1,

			/// @brief 64 bit guids of the bags in the realm bag slots (player_realm_bag_slots).
			RealmBagSlot_1 = ExtraBagSlot_1 + player_extra_bag_slots::Count_ * 2,

			/// @brief 32 bit number of unlocked additional bag slots.
			ExtraBagSlotCount = RealmBagSlot_1 + player_realm_bag_slots::Count_ * 2,

			/// @brief 32 bit number of unlocked realm bag slots.
			RealmBagSlotCount,

			/// @brief 32 bit, 1 if looted items go into the realm bags first.
			LootToRealmBags,

			// Field count
			PlayerFieldCount,
		};

		enum ItemFields
		{
			/// 64 bit guid of owning player.
			ItemOwner = ObjectFieldCount,

			/// 64 bit guid of containing object.
			Contained = ItemOwner + 2,

			/// 64 bit guid of creating player or 0 in most cases if no creator. Creator name will be displayed in tooltip to players.
			Creator = Contained + 2,

			/// 32 bit stack count.
			StackCount = Creator + 2,

			/// 32 bit duration.
			Duration,

			/// 32 bit * 5
			SpellCharges,

			ItemFlags = SpellCharges + 5,

			Enchantment,

			PropertySeed,

			RandomPropertiesID,

			ItemTextID,

			Durability,

			MaxDurability,

			ItemFieldCount
		};

		enum BagFields
		{
			/// 32 bit value representing the number of actual slots the bag supports. Maximum is 36.
			NumSlots = ItemFieldCount,

			// 36x 64 bit slots (item guids).
			Slot_1,

			BagFieldCount = Slot_1 + (36 * 2),
		};

		enum WorldObjectFields
		{
			ObjectDisplayId = ObjectFieldCount,

			ObjectTypeId,

			CreatedBy,

			ObjectFlags = CreatedBy + 2,

			RotationW,

			RotationX,

			RotationY,

			RotationZ,

			AnimProgress,

			State,

			/// @brief Per-player dynamic flags (e.g., Interactable based on quest status).
			DynamicObjectFlags,

			/// @brief 32 bit lock type ID for this world object (0 = no lock).
			LockEntry,

			WorldObjectFieldCount = DynamicObjectFlags + 2
		};
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/inventory_fields.h"
#include "game/object_type_id.h"

#include <array>
#include <cstddef>

namespace mmo
{
	/// Who may be told about the value of an object field. The world server combines the audiences a
	/// viewer belongs to (see GameObjectS::GetFieldAudience) and sends a field if it is declared for at
	/// least one of them. See docs/field-visibility.md.
	namespace field_audience
	{
		enum Type : uint8
		{
			/// Nobody. Marks a field without a declaration, which does not compile.
			None = 0,

			/// Every client which knows the object.
			Everyone = 1 << 0,

			/// The player itself, and the player at the top of the owner chain for a pet or summon.
			Owner = 1 << 1,

			/// Members of the owner's group.
			Group = 1 << 2,

			/// Players the unit is friendly to.
			Friendly = 1 << 3,

			/// Players the unit is hostile to. Neutral players are neither Friendly nor Hostile.
			Hostile = 1 << 4,

			/// The owner may see each field, whatever audience it is declared for.
			All = Everyone | Owner | Group | Friendly | Hostile
		};
	}

	/// Declares the audience of a block of consecutive fields.
	struct FieldAudienceRange
	{
		/// Index of the first field.
		uint32 first;
		/// Number of fields. A 64 bit value takes two.
		uint32 count;
		/// Combination of field_audience::Type values.
		uint8 audience;
	};

	/// Audiences of the fields units and players have. Players continue where the unit fields end.
	///
	/// Declare each new field here: a field which is missing or declared twice does not compile. When in
	/// doubt, choose Owner - a client of another player can be modified to show whatever it is sent.
	inline constexpr FieldAudienceRange UnitFieldAudiences[] = {
		{ object_fields::Guid, 2, field_audience::Everyone },
		{ object_fields::Type, 1, field_audience::Everyone },
		{ object_fields::Entry, 1, field_audience::Everyone },
		{ object_fields::Scale, 1, field_audience::Everyone },
		{ object_fields::Owner, 2, field_audience::Everyone },

		{ object_fields::Level, 1, field_audience::Everyone },
		{ object_fields::Bytes, 1, field_audience::Everyone },
		{ object_fields::FactionTemplate, 1, field_audience::Everyone },
		{ object_fields::DisplayId, 1, field_audience::Everyone },
		{ object_fields::Flags, 1, field_audience::Everyone },

		// Nameplates, target frame and party frames show health and power of any unit.
		{ object_fields::MaxHealth, 1, field_audience::Everyone },
		{ object_fields::Health, 1, field_audience::Everyone },
		{ object_fields::Mana, 3, field_audience::Everyone },
		{ object_fields::MaxMana, 3, field_audience::Everyone },
		{ object_fields::PowerType, 1, field_audience::Everyone },

		// The character sheet
		{ object_fields::Stat, MaxAttributes, field_audience::Owner },
		{ object_fields::PosStat, MaxAttributes, field_audience::Owner },
		{ object_fields::NegStat, MaxAttributes, field_audience::Owner },
		{ object_fields::Armor, 1, field_audience::Owner },
		{ object_fields::PosStatArmor, 1, field_audience::Owner },
		{ object_fields::NegStatArmor, 1, field_audience::Owner },
		{ object_fields::AttackPower, 1, field_audience::Owner },

		// Target of target, and the direction a unit looks at
		{ object_fields::TargetUnit, 2, field_audience::Everyone },

		{ object_fields::BaseAttackTime, 1, field_audience::Owner },
		{ object_fields::MinDamage, 1, field_audience::Owner },
		{ object_fields::MaxDamage, 1, field_audience::Owner },

		{ object_fields::NpcFlags, 1, field_audience::Everyone },
		{ object_fields::StandState, 1, field_audience::Everyone },
		{ object_fields::MountDisplayId, 1, field_audience::Everyone },
		{ object_fields::VirtualItem0, 1, field_audience::Everyone },
		{ object_fields::VirtualItem1, 1, field_audience::Everyone },
		{ object_fields::VirtualItem2, 1, field_audience::Everyone },
		{ object_fields::MoodEmote, 1, field_audience::Everyone },
		{ object_fields::IdlePoseEmote, 1, field_audience::Everyone },
		{ object_fields::SitPoseEmote, 1, field_audience::Everyone },
		{ object_fields::SleepPoseEmote, 1, field_audience::Everyone },

		{ object_fields::SpellDamage, 1, field_audience::Owner },
		{ object_fields::SpellHealing, 1, field_audience::Owner },
		{ object_fields::SpellCritChance, 1, field_audience::Owner },
		{ object_fields::MeleeCritChance, 1, field_audience::Owner },
		{ object_fields::ManaRegen, 1, field_audience::Owner },
		{ object_fields::ManaRegenCasting, 1, field_audience::Owner },

		// Clients predict the regeneration of their own character only.
		{ object_fields::HealthRegen, 1, field_audience::Owner },
		{ object_fields::PowerRegen, 3, field_audience::Owner },

		// Everybody plays the attack swings at this speed.
		{ object_fields::AttackSpeedMultiplier, 1, field_audience::Everyone },
	};

	/// Audiences of the fields only players have. See UnitFieldAudiences.
	inline constexpr FieldAudienceRange PlayerFieldAudiences[] = {
		{ object_fields::Xp, 1, field_audience::Owner },
		{ object_fields::NextLevelXp, 1, field_audience::Owner },
		{ object_fields::MaxLevel, 1, field_audience::Owner },
		{ object_fields::Class, 1, field_audience::Everyone },
		{ object_fields::Race, 1, field_audience::Everyone },
		{ object_fields::CharacterBytes, 1, field_audience::Owner },
		{ object_fields::Money, 1, field_audience::Owner },
		{ object_fields::Guild, 2, field_audience::Everyone },
		{ object_fields::AvailableAttributePoints, 1, field_audience::Owner },
		{ object_fields::AttributePointCost, AttributePointCostFieldCount, field_audience::Owner },
		{ object_fields::AttributePointsAssigned, AttributePointCostFieldCount, field_audience::Owner },
		{ object_fields::TalentPoints, 1, field_audience::Owner },

		// What the character wears is drawn by everybody. Which item objects these are, and what else
		// the character carries, is nobody else's business.
		{ object_fields::VisibleItem1_CREATOR, VisibleItemFieldStride * player_equipment_slots::Count_, field_audience::Everyone },
		{ object_fields::InvSlotHead, object_fields::PackSlot_1 - object_fields::InvSlotHead, field_audience::Owner },
		{ object_fields::PackSlot_1, object_fields::BankSlot_1 - object_fields::PackSlot_1, field_audience::Owner },
		{ object_fields::BankSlot_1, object_fields::BankBagSlot_1 - object_fields::BankSlot_1, field_audience::Owner },
		{ object_fields::BankBagSlot_1, object_fields::VendorBuybackSlot_1 - object_fields::BankBagSlot_1, field_audience::Owner },
		{ object_fields::VendorBuybackSlot_1, object_fields::BuybackPrice_1 - object_fields::VendorBuybackSlot_1, field_audience::Owner },
		{ object_fields::BuybackPrice_1, object_fields::BuybackTimestamp_1 - object_fields::BuybackPrice_1, field_audience::Owner },
		{ object_fields::BuybackTimestamp_1, object_fields::QuestLogSlot_1 - object_fields::BuybackTimestamp_1, field_audience::Owner },
		{ object_fields::QuestLogSlot_1, (sizeof(QuestField) / sizeof(uint32)) * MaxQuestLogSize, field_audience::Owner },
		{ object_fields::BankBagSlotCount, 1, field_audience::Owner },
		{ object_fields::Vigor, 1, field_audience::Owner },
		{ object_fields::MaxVigor, 1, field_audience::Owner },
		{ object_fields::GliderSlot, 2, field_audience::Owner },
		{ object_fields::VisibleGlider_CREATOR, VisibleItemFieldStride, field_audience::Everyone },
		{ object_fields::Breath, 1, field_audience::Owner },
		{ object_fields::MaxBreath, 1, field_audience::Owner },
		{ object_fields::BreathRate, 1, field_audience::Owner },
		{ object_fields::ExtraBagSlot_1, object_fields::RealmBagSlot_1 - object_fields::ExtraBagSlot_1, field_audience::Owner },
		{ object_fields::RealmBagSlot_1, object_fields::ExtraBagSlotCount - object_fields::RealmBagSlot_1, field_audience::Owner },
		{ object_fields::ExtraBagSlotCount, 1, field_audience::Owner },
		{ object_fields::RealmBagSlotCount, 1, field_audience::Owner },
		{ object_fields::LootToRealmBags, 1, field_audience::Owner },
	};

	/// Audience of each field of a player, by field index. The first UnitFieldCount ones apply to creatures too.
	using FieldAudienceTable = std::array<uint8, object_fields::PlayerFieldCount>;

	namespace field_audience_detail
	{
		/// Checks that the ranges declare each field from first to last (exclusive) exactly once.
		template<size_t N>
		constexpr bool DeclaresEachFieldOnce(const FieldAudienceRange (&ranges)[N], const uint32 first, const uint32 last)
		{
			uint32 next = first;
			for (const FieldAudienceRange& range : ranges)
			{
				if (range.first != next || range.count == 0 || range.audience == field_audience::None)
				{
					return false;
				}

				next += range.count;
			}

			return next == last;
		}

		template<size_t N>
		constexpr void Fill(FieldAudienceTable& table, const FieldAudienceRange (&ranges)[N])
		{
			for (const FieldAudienceRange& range : ranges)
			{
				for (uint32 i = 0; i < range.count; ++i)
				{
					table[range.first + i] = range.audience;
				}
			}
		}

		constexpr FieldAudienceTable BuildTable()
		{
			FieldAudienceTable table{};
			Fill(table, UnitFieldAudiences);
			Fill(table, PlayerFieldAudiences);
			return table;
		}

		constexpr uint8 CombineAudiences(const FieldAudienceTable& table)
		{
			uint8 result = field_audience::None;
			for (const uint8 audience : table)
			{
				result |= audience;
			}

			return result;
		}
	}

	static_assert(field_audience_detail::DeclaresEachFieldOnce(UnitFieldAudiences, 0, object_fields::UnitFieldCount),
		"UnitFieldAudiences must declare each object and unit field once, in the order of the fields");
	static_assert(field_audience_detail::DeclaresEachFieldOnce(PlayerFieldAudiences, object_fields::UnitFieldCount, object_fields::PlayerFieldCount),
		"PlayerFieldAudiences must declare each player field once, in the order of the fields");

	/// Audience of each unit and player field, by field index.
	inline constexpr FieldAudienceTable UnitAndPlayerFieldAudiences = field_audience_detail::BuildTable();

	/// All audiences at least one field is declared for. The server does not work out the others.
	inline constexpr uint8 UsedFieldAudiences = field_audience_detail::CombineAudiences(UnitAndPlayerFieldAudiences);

	/// Decides which fields one viewer is sent.
	struct FieldFilter
	{
		/// Audience of each field by index, or nullptr if each viewer may see all of them.
		const uint8* fieldAudiences = nullptr;

		/// The audiences the viewer belongs to now.
		uint8 audience = field_audience::All;

		/// The audiences the viewer belonged to when it was last sent the object.
		uint8 previousAudience = field_audience::All;

		/// Whether the viewer may see a field.
		/// @param index Index of the field.
		[[nodiscard]] constexpr bool IsVisible(const size_t index) const
		{
			return !fieldAudiences || (fieldAudiences[index] & audience) != 0;
		}

		/// Whether the viewer may see a field now that it was not sent before, so that it needs the
		/// value even if it did not change.
		/// @param index Index of the field.
		[[nodiscard]] constexpr bool IsRevealed(const size_t index) const
		{
			return fieldAudiences && IsVisible(index) && (fieldAudiences[index] & previousAudience) == 0;
		}
	};
}

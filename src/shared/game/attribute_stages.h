// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/attribute.h"

#include <algorithm>
#include <array>
#include <vector>

namespace mmo
{
	/// Highest stage an attribute can reach.
	constexpr uint32 MaxAttributeStage = 3;

	/// @brief Gets the stage of an attribute. Works with both the server (proto) and the client
	/// (proto_client) schema.
	/// @param entry The attribute, with its ascending `stagethresholds()`.
	/// @param assignedPoints Points the player assigned to the attribute. Growth, items and buffs do
	///        not count towards stages.
	/// @returns The number of thresholds reached, 0 to MaxAttributeStage.
	template<typename TAttributeEntry>
	uint32 GetAttributeStage(const TAttributeEntry& entry, const uint32 assignedPoints)
	{
		uint32 stage = 0;
		for (const uint32 threshold : entry.stagethresholds())
		{
			if (stage >= MaxAttributeStage || assignedPoints < threshold)
			{
				break;
			}

			++stage;
		}

		return stage;
	}

	/// @brief Gets the assigned points needed to reach a stage of an attribute.
	/// @param entry The attribute, with its ascending `stagethresholds()`.
	/// @param stage The stage, 1 to MaxAttributeStage.
	/// @returns The threshold, 0 if the attribute has no such stage.
	template<typename TAttributeEntry>
	uint32 GetAttributeStageThreshold(const TAttributeEntry& entry, const uint32 stage)
	{
		if (stage == 0 || stage > MaxAttributeStage || stage > static_cast<uint32>(entry.stagethresholds_size()))
		{
			return 0;
		}

		return entry.stagethresholds(static_cast<int>(stage) - 1);
	}

	/// @brief Gets the spell a stage of an attribute grants: the attribute's own spell for stage 1, the
	/// spell of the class for every later one.
	/// @param entry The attribute, with its `id()` and `stagespell()`.
	/// @param cls Class of the character, with its `attributestages()`.
	/// @param stage The stage, 1 to MaxAttributeStage.
	/// @returns The spell id, 0 if there is none.
	template<typename TAttributeEntry, typename TClassEntry>
	uint32 GetAttributeStageSpell(const TAttributeEntry& entry, const TClassEntry& cls, const uint32 stage)
	{
		if (stage == 0 || stage > MaxAttributeStage)
		{
			return 0;
		}

		if (stage == 1)
		{
			return entry.stagespell();
		}

		for (const auto& classStage : cls.attributestages())
		{
			if (classStage.attribute() == entry.id() && classStage.stage() == stage && classStage.spell() != 0)
			{
				return classStage.spell();
			}
		}

		return 0;
	}

	/// @brief Gets the spells a character has from its attribute stages: the spell of every attribute
	/// which reached stage 1, plus the class spell of the stage 2 or 3 it reached. Stage 3 replaces
	/// stage 2. Works with both the server (proto) and the client (proto_client) schema.
	/// @param attributes Attribute list message.
	/// @param cls Class of the character, with its `attributestages()`.
	/// @param assignedPoints Points the player assigned, indexed by attribute id.
	/// @returns The spell ids, ascending and without duplicates.
	template<typename TAttributes, typename TClassEntry>
	std::vector<uint32> CollectAttributeStageSpells(const TAttributes& attributes, const TClassEntry& cls, const std::array<uint32, MaxAttributes>& assignedPoints)
	{
		std::vector<uint32> spells;
		for (const auto& attribute : attributes.entry())
		{
			if (attribute.id() >= MaxAttributes)
			{
				continue;
			}

			const uint32 stage = GetAttributeStage(attribute, assignedPoints[attribute.id()]);
			if (stage == 0)
			{
				continue;
			}

			// The attribute's own spell stays beside the class spell of the reached stage. In stage 1 both
			// are the same, duplicates are removed below.
			for (const uint32 spell : { GetAttributeStageSpell(attribute, cls, 1), GetAttributeStageSpell(attribute, cls, stage) })
			{
				if (spell != 0)
				{
					spells.push_back(spell);
				}
			}
		}

		std::sort(spells.begin(), spells.end());
		spells.erase(std::unique(spells.begin(), spells.end()), spells.end());
		return spells;
	}
}

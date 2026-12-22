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

			if (attribute.stagespell() != 0)
			{
				spells.push_back(attribute.stagespell());
			}

			// Class entries only exist for stage 2 and up: stage 1 is the attribute's own spell
			if (stage < 2)
			{
				continue;
			}

			for (const auto& classStage : cls.attributestages())
			{
				if (classStage.attribute() == attribute.id() && classStage.stage() == stage && classStage.spell() != 0)
				{
					spells.push_back(classStage.spell());
				}
			}
		}

		std::sort(spells.begin(), spells.end());
		spells.erase(std::unique(spells.begin(), spells.end()), spells.end());
		return spells;
	}
}

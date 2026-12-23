// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "game/attribute.h"

#include <algorithm>
#include <array>
#include <set>
#include <sstream>
#include <string>
#include <utility>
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

	/// @brief Checks the attribute stage data for mistakes: unknown spells and attributes, stages a class can
	/// not have, several spells of a class for one stage, and thresholds that do not ascend.
	/// @param attributes Attribute list message.
	/// @param classes Class list message.
	/// @param spellExists Callable that returns whether a spell id is known.
	/// @returns One message per mistake, empty if everything is fine.
	template<typename TAttributes, typename TClasses, typename TSpellExists>
	std::vector<std::string> FindAttributeStageErrors(const TAttributes& attributes, const TClasses& classes, const TSpellExists& spellExists)
	{
		std::vector<std::string> errors;
		const auto report = [&errors](const auto&... parts)
		{
			std::ostringstream message;
			(message << ... << parts);
			errors.push_back(message.str());
		};

		std::set<uint32> attributeIds;
		for (const auto& attribute : attributes.entry())
		{
			attributeIds.insert(attribute.id());

			if (attribute.has_stagespell() && !spellExists(attribute.stagespell()))
			{
				report("Attribute ", attribute.id(), " has unknown stage spell ", attribute.stagespell());
			}

			// The first one has to be above 0 as well: a stage takes at least one point
			uint32 previous = 0;
			for (const uint32 threshold : attribute.stagethresholds())
			{
				if (threshold <= previous)
				{
					report("Attribute ", attribute.id(), " has stage thresholds that do not ascend");
					break;
				}
				previous = threshold;
			}
		}

		for (const auto& cls : classes.entry())
		{
			std::set<std::pair<uint32, uint32>> rows;
			for (const auto& row : cls.attributestages())
			{
				if (!spellExists(row.spell()))
				{
					report("Class ", cls.id(), " has unknown spell ", row.spell(), " for stage ", row.stage(), " of attribute ", row.attribute());
				}

				if (attributeIds.count(row.attribute()) == 0)
				{
					report("Class ", cls.id(), " has a spell for stage ", row.stage(), " of unknown attribute ", row.attribute());
				}

				if (row.stage() < 2 || row.stage() > MaxAttributeStage)
				{
					report("Class ", cls.id(), " has a spell for invalid stage ", row.stage(), " of attribute ", row.attribute());
				}

				if (!rows.emplace(row.attribute(), row.stage()).second)
				{
					report("Class ", cls.id(), " has more than one spell for stage ", row.stage(), " of attribute ", row.attribute());
				}
			}
		}

		return errors;
	}
}

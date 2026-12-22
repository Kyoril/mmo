// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "attribute.h"

#include <string>

namespace mmo
{
	/// @brief Gets what an attribute currently adds to one of the values it feeds, as the character
	///        window explains it. Display only, the server calculates the values themselves.
	/// The client passes the replicated attribute, a whole number. The server may count a fraction on top,
	/// so under percentage auras the result can differ from the server's by less than one attribute point.
	/// Works with both the server (proto) and the client (proto_client) class schema.
	/// @param classEntry The class whose attribute sources apply.
	/// @param attribute Id of the attribute.
	/// @param value Current value of the attribute.
	/// @param effect Name of the effect: attackPower, spellDamage, healing, crit, critDamage, health,
	///        armor, blockValue, healthRegen, mana, manaRegen, rage, energy, dodge or critTaken.
	/// @returns The contribution (percent for the chances, crit damage, rage and energy; per five
	///          seconds for the regenerations), 0 if the class has no such source.
	template<typename TClass>
	float GetAttributeEffect(const TClass& classEntry, const uint32 attribute, const float value, const std::string& effect)
	{
		// The server regenerates health and mana in ticks of two seconds.
		constexpr float TicksPerFiveSeconds = 2.5f;

		// Attack power, armor, block value: factor per point
		const auto sumFactors = [attribute, value](const auto& sources)
		{
			float sum = 0.0f;
			for (const auto& source : sources)
			{
				if (source.statid() == attribute)
				{
					sum += GetAttributeFactorPart(source, value);
				}
			}
			return sum;
		};

		// Health and mana: whole factor per point above 20. The first 20 points add one each for every
		// character and are not shown.
		const auto sumPool = [attribute, value](const auto& sources)
		{
			float sum = 0.0f;
			for (const auto& source : sources)
			{
				if (source.statid() == attribute)
				{
					sum += CountedAttributePoints(value, 20.0f) * static_cast<float>(static_cast<uint32>(source.factor()));
				}
			}
			return sum;
		};

		// Everything else: attribute points per point of the value
		const auto sumRatios = [attribute, value](const auto& sources)
		{
			float sum = 0.0f;
			for (const auto& source : sources)
			{
				if (source.attribute() == attribute && source.pointsper() != 0.0f)
				{
					sum += CountedAttributePoints(value, source.above()) / source.pointsper();
				}
			}
			return sum;
		};

		if (effect == "attackPower")
		{
			return sumFactors(classEntry.attackpowerstatsources());
		}
		if (effect == "armor")
		{
			return sumFactors(classEntry.armorstatsources());
		}
		if (effect == "blockValue")
		{
			return sumFactors(classEntry.blockvaluestatsources());
		}
		if (effect == "health")
		{
			return sumPool(classEntry.healthstatsources());
		}
		if (effect == "mana")
		{
			return sumPool(classEntry.manastatsources());
		}
		if (effect == "healthRegen")
		{
			return sumRatios(classEntry.healthregensources()) * TicksPerFiveSeconds;
		}
		if (effect == "manaRegen")
		{
			return sumRatios(classEntry.manaregensources()) * TicksPerFiveSeconds;
		}
		if (effect == "spellDamage")
		{
			return sumRatios(classEntry.spelldamagesources());
		}
		if (effect == "healing")
		{
			return sumRatios(classEntry.healingsources());
		}
		// Classes list the same sources for melee and spell crit, so one number stands for both.
		if (effect == "crit")
		{
			return sumRatios(classEntry.meleecritsources());
		}
		if (effect == "critDamage")
		{
			return sumRatios(classEntry.critdamagesources());
		}
		if (effect == "rage")
		{
			return sumRatios(classEntry.ragegenerationsources());
		}
		if (effect == "energy")
		{
			return sumRatios(classEntry.energyregensources());
		}
		if (effect == "dodge")
		{
			return sumRatios(classEntry.dodgesources());
		}
		if (effect == "critTaken")
		{
			return sumRatios(classEntry.crittakensources());
		}

		return 0.0f;
	}
}

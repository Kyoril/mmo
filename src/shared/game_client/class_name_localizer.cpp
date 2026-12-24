// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "class_name_localizer.h"

#include <cctype>

namespace mmo
{
	namespace
	{
		/// Builds the key of a name: the prefix followed by the uppercased name.
		std::string BuildNameKey(const char* prefix, const std::string& name)
		{
			if (name.empty())
			{
				return std::string();
			}

			std::string key = prefix;
			key.reserve(key.size() + name.size());

			for (const char character : name)
			{
				// Keys never contain spaces or dashes, those become underscores.
				if (character == ' ' || character == '-')
				{
					key.push_back('_');
				}
				else
				{
					key.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(character))));
				}
			}

			return key;
		}

		/// Returns the translation of the key, or the base name if there is none.
		const std::string& LocalizeName(const std::string& name, const std::string& key, const LocalizationLookup& lookup)
		{
			if (name.empty() || !lookup)
			{
				return name;
			}

			// A locale which does not define the key (or leaves it empty) keeps the english name.
			const std::string* translation = lookup(key);
			if (translation && !translation->empty())
			{
				return *translation;
			}

			return name;
		}
	}

	std::string GetClassNameLocalizationKey(const std::string& className)
	{
		return BuildNameKey("CLASS_", className);
	}

	const std::string& LocalizeClassName(const std::string& className, const LocalizationLookup& lookup)
	{
		return LocalizeName(className, GetClassNameLocalizationKey(className), lookup);
	}

	std::string GetRaceNameLocalizationKey(const std::string& raceName)
	{
		return BuildNameKey("RACE_", raceName);
	}

	const std::string& LocalizeRaceName(const std::string& raceName, const LocalizationLookup& lookup)
	{
		return LocalizeName(raceName, GetRaceNameLocalizationKey(raceName), lookup);
	}
}

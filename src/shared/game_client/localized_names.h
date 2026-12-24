// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <string>

namespace mmo
{
	/// @brief Translates a class name from the game data using the active locale's Localization.txt.
	///
	/// Everything that shows a class name to the player should go through this.
	///
	/// @param className The base (english) class name as stored in the game data. Has to outlive
	///        the returned reference, which aliases it when no translation exists.
	/// @return The translation for the active locale, or @p className unchanged if there is none.
	[[nodiscard]] const std::string& LocalizeClassDisplayName(const std::string& className);

	/// @brief Translates a race name from the game data using the active locale's Localization.txt.
	///
	/// Everything that shows a race name to the player should go through this.
	///
	/// @param raceName The base (english) race name as stored in the game data. Has to outlive
	///        the returned reference, which aliases it when no translation exists.
	/// @return The translation for the active locale, or @p raceName unchanged if there is none.
	[[nodiscard]] const std::string& LocalizeRaceDisplayName(const std::string& raceName);
}

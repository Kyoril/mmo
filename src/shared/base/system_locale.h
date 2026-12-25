// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

/**
 * @file system_locale.h
 *
 * @brief Picks the game language that matches the language of the operating system.
 */

#pragma once

#include "localization.h"

#include <string>

namespace mmo
{
	/// @brief Maps a system language tag to a language the game ships.
	/// @param tag A BCP 47 tag or POSIX locale name such as "de-AT", "fr_CA.UTF-8" or "ru".
	/// @return The matching language, or enUS for languages the game is not translated to. English of
	///         any region is enUS, because no enGB data is shipped.
	LocaleIndex LocaleFromLanguageTag(const std::string& tag);

	/// @brief Returns the display language of the operating system for the current user.
	/// @return A language tag, or an empty string if the system does not tell.
	std::string GetSystemLanguageTag();

	/// @brief Returns the game language for the operating system's language, enUS as fallback.
	LocaleIndex GetSystemLocale();
}

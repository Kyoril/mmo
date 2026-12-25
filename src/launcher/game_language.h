// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/localization.h"

#include <array>
#include <filesystem>
#include <optional>

namespace mmo
{
	/// The languages the game ships, in the order they are offered.
	constexpr std::array<LocaleIndex, 4> GameLanguages = {
		LocaleIndex::enUS, LocaleIndex::deDE, LocaleIndex::frFR, LocaleIndex::ruRU };

	/// The client's config script relative to the game directory. The language lives there and
	/// nowhere else, so that the launcher and the options of the game cannot disagree.
	constexpr const char* GameConfigPath = "Config/Config.cfg";

	/// Reads the chosen language from the client's config script.
	/// @return Nothing if no language has been chosen yet, which is the case until the first start.
	std::optional<LocaleIndex> ReadGameLanguage(const std::filesystem::path& configFile);

	/// Stores the language in the client's config script and keeps every other line.
	/// @return False if the file could not be written; an existing file is untouched in that case.
	bool WriteGameLanguage(const std::filesystem::path& configFile, LocaleIndex language);
}

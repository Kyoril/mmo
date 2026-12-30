// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <fstream>
#include <iterator>
#include <string>

namespace
{
	std::string readTextFile(const std::string& path)
	{
		std::ifstream file(path);
		REQUIRE(file);
		return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
	}
}

TEST_CASE("The combat texts of attacks without damage are localized", "[localization][combat_text]")
{
	const char* keys[] = { "COMBAT_IMMUNE", "COMBAT_BLOCKED", "COMBAT_DODGED", "COMBAT_PARRIED", "COMBAT_MISSED" };

	SECTION("The client looks every text up")
	{
		const std::string source = readTextFile(std::string(MMO_CLIENT_SOURCE_DIR) + "/systems/combat_log_client.cpp");
		for (const char* key : keys)
		{
			INFO(key);
			CHECK(source.find(std::string("damageText = Localize(FrameManager::Get().GetLocalization(), \"") + key + "\")") != std::string::npos);
		}

		// No text of a swing is written into the code.
		CHECK(source.find("damageText = \"") == std::string::npos);
	}

	SECTION("Every locale has every text")
	{
		for (const char* locale : { "enUS", "deDE", "frFR", "ruRU" })
		{
			const std::string content = readTextFile(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
			for (const char* key : keys)
			{
				INFO(locale << " " << key);
				const std::string start = std::string("(key = \"") + key + "\", string = \"";
				const auto begin = content.find(start);
				REQUIRE(begin != std::string::npos);
				CHECK(content.find(start, begin + 1) == std::string::npos);
				CHECK(content[begin + start.size()] != '"');
			}
		}
	}
}

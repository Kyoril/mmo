// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include "base/system_locale.h"

using namespace mmo;

TEST_CASE("System languages map to the languages the game ships", "[localization]")
{
	CHECK(LocaleFromLanguageTag("de-DE") == LocaleIndex::deDE);
	CHECK(LocaleFromLanguageTag("de-AT") == LocaleIndex::deDE);
	CHECK(LocaleFromLanguageTag("DE") == LocaleIndex::deDE);
	CHECK(LocaleFromLanguageTag("fr_CA.UTF-8") == LocaleIndex::frFR);
	CHECK(LocaleFromLanguageTag("ru-RU") == LocaleIndex::ruRU);
	CHECK(LocaleFromLanguageTag("en-GB") == LocaleIndex::enUS);
}

TEST_CASE("System languages without a translation fall back to English", "[localization]")
{
	for (const char* tag : { "", "C", "POSIX", "pl-PL", "zh-Hans-CN", "frr-DE", "den-CA", "-de" })
	{
		INFO(tag);
		CHECK(LocaleFromLanguageTag(tag) == LocaleIndex::enUS);
	}
}

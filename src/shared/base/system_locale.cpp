// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "system_locale.h"

#include <cctype>
#include <cstdlib>
#include <vector>

#ifdef _WIN32
#	ifndef NOMINMAX
#		define NOMINMAX
#	endif
#	include <Windows.h>
#elif defined(__APPLE__)
#	include <CoreFoundation/CoreFoundation.h>
#endif

namespace mmo
{
	LocaleIndex LocaleFromLanguageTag(const std::string& tag)
	{
		// Only the language decides, so "de-AT" and "de_CH.UTF-8" both get German. Comparing the whole
		// subtag keeps three letter languages such as "den" or "frr" from matching.
		std::string language;
		for (const char c : tag)
		{
			if (!std::isalpha(static_cast<unsigned char>(c)))
			{
				break;
			}
			language += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		}

		if (language == "de") { return LocaleIndex::deDE; }
		if (language == "fr") { return LocaleIndex::frFR; }
		if (language == "ru") { return LocaleIndex::ruRU; }
		return LocaleIndex::enUS;
	}

	std::string GetSystemLanguageTag()
	{
#ifdef _WIN32
		// The display language, not the regional format: those often differ, and the display language
		// is the one the player reads everything else in.
		ULONG languageCount = 0;
		ULONG bufferLength = 0;
		if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &languageCount, nullptr, &bufferLength) || bufferLength == 0)
		{
			return {};
		}

		std::vector<wchar_t> buffer(bufferLength, L'\0');
		if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &languageCount, buffer.data(), &bufferLength) || languageCount == 0)
		{
			return {};
		}

		// The list is separated by zeros and ordered by preference. Language tags are plain ASCII.
		std::string tag;
		for (size_t i = 0; i < buffer.size() && buffer[i] != L'\0'; ++i)
		{
			tag += static_cast<char>(buffer[i]);
		}
		return tag;
#elif defined(__APPLE__)
		std::string tag;
		if (const CFArrayRef languages = CFLocaleCopyPreferredLanguages())
		{
			if (CFArrayGetCount(languages) > 0)
			{
				char buffer[64] = {};
				const auto language = static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, 0));
				if (CFStringGetCString(language, buffer, sizeof(buffer), kCFStringEncodingUTF8))
				{
					tag = buffer;
				}
			}
			CFRelease(languages);
		}
		return tag;
#else
		for (const char* name : { "LC_ALL", "LC_MESSAGES", "LANG" })
		{
			const char* value = std::getenv(name);
			if (value && *value)
			{
				return value;
			}
		}
		return {};
#endif
	}

	LocaleIndex GetSystemLocale()
	{
		return LocaleFromLanguageTag(GetSystemLanguageTag());
	}
}

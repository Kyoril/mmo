// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"
#include "game_language.h"
#include "launcher_content.h"
#include "launcher_model.h"
#include "launcher_strings.h"

#include <chrono>
#include <fstream>
#include <iterator>

using namespace mmo;

namespace
{
	/// A game folder of its own, removed afterwards.
	struct GameFolder
	{
		std::filesystem::path path = std::filesystem::temp_directory_path() /
			("launcher-language-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		std::filesystem::path config = path / GameConfigPath;

		~GameFolder()
		{
			std::error_code error;
			std::filesystem::remove_all(path, error);
		}

		void Write(const std::string& text) const
		{
			std::filesystem::create_directories(config.parent_path());
			std::ofstream(config, std::ios::binary) << text;
		}

		std::string Read() const
		{
			std::ifstream file(config);
			return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		}
	};

	/// Puts the language back, because it is shared by all tests of the process.
	struct LanguageScope
	{
		explicit LanguageScope(const LocaleIndex language) { SetLauncherLanguage(language); }
		~LanguageScope() { SetLauncherLanguage(LocaleIndex::enUS); }
	};

	size_t countPlaceholders(const std::string& text)
	{
		size_t count = 0;
		for (char digit = '0'; digit <= '9'; ++digit)
		{
			count += text.find(std::string("{") + digit + "}") != std::string::npos ? 1 : 0;
		}
		return count;
	}
}

TEST_CASE("A fresh installation has no language until one is chosen", "[launcher][language]")
{
	const GameFolder folder;
	CHECK_FALSE(ReadGameLanguage(folder.config).has_value());

	// The config folder does not exist before the first start of the game either.
	REQUIRE(WriteGameLanguage(folder.config, LocaleIndex::frFR));
	CHECK(ReadGameLanguage(folder.config) == LocaleIndex::frFR);
	CHECK(folder.Read() == "set locale frFR\n");
}

TEST_CASE("Changing the language keeps all other game settings", "[launcher][language]")
{
	const GameFolder folder;
	folder.Write("set gxResolution 1920x1080\r\nset locale enUS\r\nset dataPath \"C:\\My Games\\Data\"\r\n");
	REQUIRE(ReadGameLanguage(folder.config) == LocaleIndex::enUS);
	REQUIRE(WriteGameLanguage(folder.config, LocaleIndex::ruRU));
	CHECK(folder.Read() == "set gxResolution 1920x1080\nset dataPath \"C:\\My Games\\Data\"\nset locale ruRU\n");
	CHECK_FALSE(std::filesystem::exists(folder.config.string() + ".tmp"));
}

TEST_CASE("The language is read the way the client reads its config", "[launcher][language]")
{
	const GameFolder folder;
	folder.Write("# set locale frFR\nset localeOther ruRU\n");
	CHECK_FALSE(ReadGameLanguage(folder.config).has_value());
	folder.Write("set locale frFR\n  set  locale  \"deDE\"\n");
	CHECK(ReadGameLanguage(folder.config) == LocaleIndex::deDE);
	// Chosen, but nothing the launcher offers: the player is not asked again.
	folder.Write("set locale enGB\n");
	CHECK(ReadGameLanguage(folder.config) == LocaleIndex::enUS);
}

TEST_CASE("Every launcher text exists in every language", "[launcher][language]")
{
	for (int i = 0; i < static_cast<int>(LauncherText::Count); ++i)
	{
		const auto id = static_cast<LauncherText>(i);
		const std::string english = GetLauncherText(id, LocaleIndex::enUS);
		for (const LocaleIndex language : GameLanguages)
		{
			INFO("text " << i << " in " << LocaleCode(language));
			const std::string text = GetLauncherText(id, language);
			CHECK_FALSE(text.empty());
			CHECK(countPlaceholders(text) == countPlaceholders(english));
		}
	}
	// Proves that the compiler took the source for UTF-8.
	CHECK(std::string(GetLanguageName(LocaleIndex::ruRU)) ==
		"\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9");
}

TEST_CASE("The embedded articles are complete in every language", "[launcher][language]")
{
	for (const LocaleIndex language : GameLanguages)
	{
		INFO(LocaleCode(language));
		const LanguageScope scope(language);
		LauncherContent content;
		content.Load("does-not-exist");
		CHECK(content.GetNews().size() == 3);
		REQUIRE(content.GetPatches().size() == 1);
		CHECK(content.GetPatches().front().title.find("{0}") == std::string::npos);
	}
}

TEST_CASE("A status set before a language change follows the change", "[launcher][language]")
{
	LauncherModel model;
	uint32 version = 0;
	UpdateSnapshot snapshot;
	model.SetReady(LauncherText::UpToDate);
	REQUIRE(model.TryGetSnapshot(snapshot, version));
	CHECK(snapshot.statusText.Resolve() == "Game is up-to-date!");
	const LanguageScope scope(LocaleIndex::deDE);
	CHECK(snapshot.statusText.Resolve() == "Das Spiel ist auf dem neuesten Stand!");
	CHECK(LocalizedText(LauncherText::UpdateFailed, { "{0} {1}" }).Resolve() == "Update fehlgeschlagen: {0} {1}");
	CHECK(LocalizedText("disk full").Resolve() == "disk full");
}

TEST_CASE("Published articles use the translation and fall back to the original", "[launcher][language]")
{
	LauncherArticle article;
	article.title = "News";
	article.date = "Today";
	article.summary = "Summary";
	article.body = "Body";
	article.image = "https://content.example/a.png";
	article.translations[LocaleIndex::deDE] = { "Neuigkeiten", "", "Zusammenfassung", "Text" };

	const LauncherArticle german = LocalizeArticle(article, LocaleIndex::deDE);
	CHECK(german.title == "Neuigkeiten");
	CHECK(german.date == "Today");
	CHECK(german.body == "Text");
	CHECK(german.image == article.image);
	CHECK(LocalizeArticle(article, LocaleIndex::frFR).title == "News");
}

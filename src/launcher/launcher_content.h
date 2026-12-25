// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/localization.h"

#include <map>
#include <string>
#include <vector>

namespace mmo
{
	/// The texts of an article in another language. Empty fields use the original.
	struct LauncherArticleTranslation
	{
		std::string title;
		std::string date;
		std::string summary;
		std::string body;
	};

	/// A plain-text article. Body supports paragraphs, ## headings and - bullets.
	struct LauncherArticle
	{
		std::string title;
		std::string date;
		std::string summary;
		std::string body;
		std::string image;
		std::map<LocaleIndex, LauncherArticleTranslation> translations;
	};

	/// Returns the article with its texts in `language` as far as they are translated.
	LauncherArticle LocalizeArticle(const LauncherArticle& article, LocaleIndex language);

	/// Loads bounded UTF-8 content files; invalid files retain the embedded fallback.
	class LauncherContent
	{
	  public:
		/// Loads the embedded articles in the launcher's language, then the optional launcher_content/news.txt and patches.txt in the game directory.
		void Load(const std::string& directory);
		/// Parses articles separated by a line containing ---. First three lines are metadata.
		static std::vector<LauncherArticle> Parse(const std::string& text);
		/// Applies remotely published lists in the launcher's language, retaining fallback lists when omitted.
		void Apply(const std::vector<LauncherArticle>& news, const std::vector<LauncherArticle>& patches);
		/// Current news, newest first.
		const std::vector<LauncherArticle>& GetNews() const
		{
			return m_news;
		}
		/// Current patch notes, newest first.
		const std::vector<LauncherArticle>& GetPatches() const
		{
			return m_patches;
		}

	  private:
		std::vector<LauncherArticle> m_news;
		std::vector<LauncherArticle> m_patches;
	};
} // namespace mmo

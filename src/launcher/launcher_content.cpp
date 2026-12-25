// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "launcher_content.h"
#include "launcher_strings.h"
#include "version.h"
#include <fstream>
#include <sstream>

namespace mmo
{
	namespace
	{
		constexpr size_t MaxContentBytes = 256 * 1024;

		void loadFile(const std::string& path, std::vector<LauncherArticle>& articles)
		{
			std::ifstream file(path, std::ios::binary | std::ios::ate);
			if (!file || file.tellg() <= 0 || file.tellg() > static_cast<std::streamoff>(MaxContentBytes))
			{
				return;
			}
			std::string text(static_cast<size_t>(file.tellg()), '\0');
			file.seekg(0);
			if (!file.read(text.data(), static_cast<std::streamsize>(text.size())))
			{
				return;
			}
			auto parsed = LauncherContent::Parse(text);
			if (!parsed.empty())
			{
				articles = std::move(parsed);
			}
		}
	} // namespace

	std::vector<LauncherArticle> LauncherContent::Parse(const std::string& text)
	{
		std::vector<LauncherArticle> result;
		if (text.size() > MaxContentBytes || text.find('\0') != std::string::npos)
		{
			return result;
		}
		std::istringstream stream(text);
		LauncherArticle article;
		size_t lineIndex = 0;
		const auto append = [&]()
		{
			if (!article.title.empty() && !article.summary.empty() && !article.body.empty() && result.size() < 32)
			{
				result.push_back(article);
			}
			article = {};
			lineIndex = 0;
		};
		std::string line;
		while (std::getline(stream, line))
		{
			if (!line.empty() && line.back() == '\r')
			{
				line.pop_back();
			}
			if (lineIndex == 0 && line.compare(0, 3, "\xEF\xBB\xBF") == 0)
			{
				line.erase(0, 3);
			}
			if (line == "---")
			{
				append();
				continue;
			}
			switch (lineIndex++)
			{
			case 0:
				article.title = line.substr(0, 180);
				break;
			case 1:
				article.date = line.substr(0, 80);
				break;
			case 2:
				article.summary = line.substr(0, 400);
				break;
			default:
				article.body += line + '\n';
				break;
			}
		}
		append();
		return result;
	}

	LauncherArticle LocalizeArticle(const LauncherArticle& article, const LocaleIndex language)
	{
		LauncherArticle result = article;
		const auto it = article.translations.find(language);
		if (it != article.translations.end())
		{
			const auto apply = [](std::string& target, const std::string& translation)
			{
				if (!translation.empty())
				{
					target = translation;
				}
			};
			apply(result.title, it->second.title);
			apply(result.date, it->second.date);
			apply(result.summary, it->second.summary);
			apply(result.body, it->second.body);
		}
		return result;
	}

	void LauncherContent::Apply(const std::vector<LauncherArticle>& news, const std::vector<LauncherArticle>& patches)
	{
		if (!news.empty())
		{
			m_news.clear();
			for (const LauncherArticle& article : news)
			{
				m_news.push_back(LocalizeArticle(article, GetLauncherLanguage()));
			}
		}
		if (!patches.empty())
		{
			m_patches.clear();
			for (const LauncherArticle& article : patches)
			{
				m_patches.push_back(LocalizeArticle(article, GetLauncherLanguage()));
			}
		}
	}

	void LauncherContent::Load(const std::string& directory)
	{
		m_news = Parse(Tr(LauncherText::EmbeddedNews));
		m_patches = Parse(Tr(LauncherText::EmbeddedPatchNotes, { MMO_LAUNCHER_VERSION_STR }));
		loadFile(directory + "/launcher_content/news.txt", m_news);
		loadFile(directory + "/launcher_content/patches.txt", m_patches);
	}
} // namespace mmo

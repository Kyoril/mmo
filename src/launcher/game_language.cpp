// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_language.h"

#include "base/utilities.h"
#include "log/default_log_levels.h"

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

namespace mmo
{
	namespace
	{
		/// True for "set locale <value>", read the way the client's console reads it.
		bool parseLanguageLine(const std::string& rawLine, std::string& value)
		{
			const std::string line = Trim(rawLine);
			std::string name;
			return line.compare(0, 4, "set ") == 0 && ParseConfigAssignment(line.substr(4), name, value) && name == "locale";
		}
	}

	std::optional<LocaleIndex> ReadGameLanguage(const std::filesystem::path& configFile)
	{
		std::optional<LocaleIndex> result;
		std::ifstream file(configFile);
		std::string line;
		std::string value;
		while (std::getline(file, line))
		{
			// The client runs the script from top to bottom, so the last assignment counts.
			if (parseLanguageLine(line, value))
			{
				const LocaleIndex language = LocaleIndexFromString(value);
				const bool offered = std::find(GameLanguages.begin(), GameLanguages.end(), language) != GameLanguages.end();
				result = offered ? language : LocaleIndex::enUS;
			}
		}
		return result;
	}

	bool WriteGameLanguage(const std::filesystem::path& configFile, const LocaleIndex language)
	{
		std::error_code error;
		std::filesystem::create_directories(configFile.parent_path(), error);

		std::vector<std::string> lines;
		const bool exists = std::filesystem::exists(configFile, error);
		if (error)
		{
			return false;
		}
		if (exists)
		{
			// Never replace a file that could not be read: it holds all settings of the player.
			std::ifstream file(configFile);
			if (!file)
			{
				ELOG("Could not read the game settings to change the language");
				return false;
			}
			std::string line;
			while (std::getline(file, line))
			{
				if (!line.empty() && line.back() == '\r')
				{
					line.pop_back();
				}
				lines.push_back(line);
			}
			if (file.bad())
			{
				return false;
			}
		}

		std::string value;
		lines.erase(std::remove_if(lines.begin(), lines.end(),
						[&value](const std::string& line) { return parseLanguageLine(line, value); }),
			lines.end());
		lines.push_back(std::string("set locale ") + LocaleCode(language));

		// Written aside and moved into place, so a full disk cannot cost the player the settings.
		std::filesystem::path temporary = configFile;
		temporary += ".tmp";
		{
			std::ofstream file(temporary, std::ios::trunc);
			for (const std::string& line : lines)
			{
				file << line << "\n";
			}
			file.flush();
			if (!file)
			{
				ELOG("Could not write the game language");
				file.close();
				std::filesystem::remove(temporary, error);
				return false;
			}
		}
		std::filesystem::rename(temporary, configFile, error);
		if (error)
		{
			ELOG("Could not replace the game settings: " << error.message());
			std::error_code removeError;
			std::filesystem::remove(temporary, removeError);
			return false;
		}
		return true;
	}
}

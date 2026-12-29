// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "load_options.h"

#include <charconv>
#include <string_view>

namespace mmo
{
	namespace
	{
		template<typename T>
		bool ParseNumber(const std::string_view text, T& value)
		{
			const char* const end = text.data() + text.size();
			const auto [position, error] = std::from_chars(text.data(), end, value);
			return error == std::errc() && position == end;
		}

		bool ParseAddress(const std::string_view text, ServerAddress& address)
		{
			const size_t colon = text.rfind(':');
			if (colon == std::string_view::npos || colon == 0 || !ParseNumber(text.substr(colon + 1), address.port) || address.port == 0)
			{
				return false;
			}
			address.host = String(text.substr(0, colon));
			return true;
		}

		/// Reads addresses separated by commas.
		bool ParseAddresses(std::string_view text, std::vector<ServerAddress>& addresses)
		{
			addresses.clear();
			for (;;)
			{
				const size_t comma = text.find(',');
				if (!ParseAddress(text.substr(0, comma), addresses.emplace_back()))
				{
					return false;
				}
				if (comma == std::string_view::npos)
				{
					return true;
				}
				text.remove_prefix(comma + 1);
			}
		}

		/// Reads "--<action>-seconds".
		bool ParseInterval(const std::string_view name, const std::string_view text, LoadProfile& profile, bool& isKnown)
		{
			for (size_t i = 0; i < profile.intervals.size(); ++i)
			{
				if (name == String("--") + GetName(static_cast<LoadAction>(i)) + "-seconds")
				{
					isKnown = true;
					uint32 seconds = 0;
					if (!ParseNumber(text, seconds))
					{
						return false;
					}
					profile.intervals[i] = static_cast<GameTime>(seconds) * 1000;
					return true;
				}
			}
			return false;
		}
	}

	std::optional<LoadOptions> ParseOptions(const int argc, const char* const* argv, String& error)
	{
		LoadOptions options;
		for (int i = 1; i < argc; ++i)
		{
			const std::string_view name = argv[i];
			if (name == "--check-node")
			{
				options.mode = LoadOptions::Mode::CheckNode;
				continue;
			}
			if (name == "--prepare")
			{
				options.mode = LoadOptions::Mode::Prepare;
				continue;
			}

			const std::string_view value = i + 1 < argc ? argv[i + 1] : "";
			bool isKnown = true;
			bool isValid = false;
			if (name == "--clients") { isValid = ParseNumber(value, options.clients) && options.clients > 0; }
			else if (name == "--nodes") { isValid = ParseNumber(value, options.nodes) && options.nodes > 0; }
			else if (name == "--logins-per-second") { isValid = ParseNumber(value, options.loginsPerSecond) && options.loginsPerSecond > 0; }
			else if (name == "--seconds") { isValid = ParseNumber(value, options.seconds) && options.seconds > 0; }
			else if (name == "--grouped-percent") { isValid = ParseNumber(value, options.profile.groupedPercent) && options.profile.groupedPercent <= 100; }
			else if (name == "--group-size") { isValid = ParseNumber(value, options.profile.groupSize) && options.profile.groupSize >= 2 && options.profile.groupSize <= 5; }
			else if (name == "--realm") { isValid = ParseAddresses(value, options.realms); }
			else if (name == "--world") { isValid = ParseAddress(value, options.world); }
			else if (name == "--data") { options.dataFolder = String(value); isValid = !value.empty(); }
			else if (name == "--play-workers")
			{
				isValid = ParseNumber(value, options.playedWorkers) && options.playedWorkers > 0;
				options.mode = LoadOptions::Mode::MeasureHub;
			}
			else if (name == "--maps") { isValid = ParseNumber(value, options.maps) && options.maps >= 2; }
			else if (name == "--first-character") { isValid = ParseNumber(value, options.firstCharacter) && options.firstCharacter > 0; }
			else if (name == "--lose-worker-after") { isValid = ParseNumber(value, options.loseWorkerAfter) && options.loseWorkerAfter > 0; }
			else if (name == "--password-logins")
			{
				isValid = ParseNumber(value, options.loginsPerSecond) && options.loginsPerSecond > 0;
				options.mode = LoadOptions::Mode::PasswordLogins;
			}
			else if (name == "--login") { isValid = ParseAddress(value, options.login); }
			else if (name == "--report") { options.reportFile = String(value); isValid = !value.empty(); }
			else
			{
				isKnown = false;
				isValid = ParseInterval(name, value, options.profile, isKnown);
			}

			if (!isKnown)
			{
				error = "unknown option " + String(name);
				return std::nullopt;
			}
			if (!isValid)
			{
				error = "option " + String(name) + " does not take the value '" + String(value) + "'";
				return std::nullopt;
			}
			++i;
		}
		return options;
	}
}

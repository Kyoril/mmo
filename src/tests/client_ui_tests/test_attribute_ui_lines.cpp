// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>

#include "lua/lua.hpp"

// Attributes are game data. The UI must name them from the data (GetAttributeName and friends)
// instead of a hard-coded list of five, both in item tooltips and in the level up chat lines.

namespace
{
	const std::string g_tooltipScript = std::string(MMO_UI_SCRIPT_DIR) + "/GameTooltip.lua";
	const std::string g_chatScript = std::string(MMO_UI_SCRIPT_DIR) + "/ChatFrame.lua";
	const std::string g_characterScript = std::string(MMO_UI_SCRIPT_DIR) + "/CharacterWindow.lua";

	/// Two attributes with non-default ids and names, so nothing can pass by matching the
	/// shipped Stamina .. Spirit by accident.
	const char* g_stubs = R"lua(
		lines = "";

		local attributes = {
			{ id = 1, name = "Might", levelUp = "Might +%d" },
			{ id = 7, name = "Luck", levelUp = "" },
		};
		local gains = { [1] = 3, [7] = 2 };

		function GetNumAttributes() return #attributes; end
		function GetAttributeInfo(index)
			local a = attributes[index + 1];
			if not a then return -1, "", ""; end
			return a.id, a.name, "";
		end
		function GetAttributeName(id)
			for _, a in ipairs(attributes) do if a.id == id then return a.name; end end
			return "";
		end
		function GetAttributeLevelUpText(id)
			for _, a in ipairs(attributes) do if a.id == id then return a.levelUp; end end
			return "";
		end
		function GetLevelUpAttributeGain(id) return gains[id] or 0; end

		function Localize(key) return key; end
		function GameTooltip_AddLine(text) lines = lines .. text .. ";"; end
		function PlaySoundEntry() end
		ChatFrame = { AddMessage = function(self, text) lines = lines .. text .. ";"; end };
	)lua";

	void Run(lua_State* state, const char* chunk)
	{
		if (luaL_loadstring(state, chunk) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK)
		{
			FAIL(lua_tostring(state, -1));
		}
	}

	void RunFile(lua_State* state, const std::string& path)
	{
		if (luaL_loadfile(state, path.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK)
		{
			FAIL(lua_tostring(state, -1));
		}
	}

	std::string Lines(lua_State* state)
	{
		lua_getglobal(state, "lines");
		std::string result = lua_tostring(state, -1);
		lua_pop(state, 1);
		return result;
	}

	lua_State* NewState(const std::string& script)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);
		Run(state, g_stubs);
		RunFile(state, script);
		return state;
	}
}

TEST_CASE("Item tooltips name attribute stats from the game data", "[attribute_ui]")
{
	lua_State* state = NewState(g_tooltipScript);

	// The script defines the real GameTooltip_AddLine, which needs tooltip frames: record instead
	Run(state, "function GameTooltip_AddLine(text) lines = lines .. text .. \";\"; end");

	// Slot 0: attribute 7, slot 1: a non-attribute stat, slot 2: an attribute that no longer
	// exists (skipped), slot 3: unused (ends the list), slot 4: never reached.
	Run(state, R"lua(
		local stats = {
			[0] = { attribute = 7, type = nil, value = 5 },
			[1] = { attribute = -1, type = "MANA", value = 20 },
			[2] = { attribute = 3, type = nil, value = 9 },
			[3] = { attribute = -1, type = nil, value = 0 },
			[4] = { attribute = 1, type = nil, value = 4 },
		};
		local item = {
			GetStatAttribute = function(self, i) return stats[i] and stats[i].attribute or -1; end,
			GetStatType = function(self, i) return stats[i] and stats[i].type or nil; end,
			GetStatValue = function(self, i) return stats[i] and stats[i].value or 0; end,
		};
		GameTooltip_AddItemStatLines(item);
	)lua");

	CHECK(Lines(state) == "+5 Luck;+20 MANA;");
	lua_close(state);
}

TEST_CASE("Level up chat prints the gain of every attribute that has a level up line", "[attribute_ui]")
{
	lua_State* state = NewState(g_chatScript);

	Run(state, "ChatFrame_OnPlayerLevelUp(nil, 5, 0, 0, 0, 0);");

	// Luck gained 2 but has no level up line; LEVEL_UP is the untranslated key from the stub
	CHECK(Lines(state) == "LEVEL_UP;Might +3;");
	lua_close(state);
}

TEST_CASE("The attribute tooltip prints one line per effect the attribute has", "[attribute_ui]")
{
	lua_State* state = NewState(g_characterScript);

	Run(state, R"lua(
		function GetAttributeInfo(index)
			if index == 0 then return 1, "Might", "About Might."; end
			if index == 1 then return 7, "Luck", ""; end
			return -1, "", "";
		end
		function Localize(key) return key .. " %.1f"; end
		function GameTooltip_Clear() end
		GameTooltip = { ClearAnchors = function() end, SetAnchor = function() end, Show = function() end };
		AnchorPoint = {};

		effects = { [1] = { attackPower = 56, critTaken = 2.5, healing = 0 }, [7] = {} };
		local player = {
			GetAttributeEffect = function(self, id, effect) return effects[id][effect] or 0; end,
		};
		function GetUnit() return player; end
	)lua");

	Run(state, "CharacterWindow_StatLabel_OnEnter({}, 1);");
	CHECK(Lines(state) == "Might;About Might.;ATTRIBUTE_EFFECT_ATTACK_POWER 56.0;ATTRIBUTE_EFFECT_CRIT_TAKEN 2.5;");

	// Neither a description nor an effect: say so instead of showing an empty tooltip
	Run(state, "lines = \"\"; CharacterWindow_StatLabel_OnEnter({}, 7);");
	CHECK(Lines(state) == "Luck;CHARACTER_STAT_NO_BONUS %.1f;");
	lua_close(state);
}

TEST_CASE("Every effect line of the attribute tooltip exists in all locales with one number", "[attribute_ui]")
{
	const char* keys[] = {
		"ATTACK_POWER", "SPELL_DAMAGE", "HEALING", "CRIT", "CRIT_DAMAGE", "HEALTH", "ARMOR", "BLOCK_VALUE",
		"HEALTH_REGEN", "MANA", "MANA_REGEN", "RAGE", "ENERGY", "DODGE", "CRIT_TAKEN"
	};

	for (const char* locale : { "enUS", "deDE", "frFR", "ruRU" })
	{
		std::ifstream file(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
		REQUIRE(file);
		const std::string content{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		for (const char* key : keys)
		{
			INFO(locale << " " << key);
			const std::string start = std::string("(key = \"ATTRIBUTE_EFFECT_") + key + "\", string = \"";
			const auto begin = content.find(start);
			REQUIRE(begin != std::string::npos);
			CHECK(content.find(start, begin + 1) == std::string::npos);

			std::string text = content.substr(begin + start.size(), content.find('\n', begin) - begin - start.size());
			for (auto percent = text.find("%%"); percent != std::string::npos; percent = text.find("%%"))
			{
				text.erase(percent, 2);
			}
			CHECK(std::count(text.begin(), text.end(), '%') == 1);
		}
	}
}

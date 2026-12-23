// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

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
		function GameTooltip_AnchorToFrame() end
		function GetAttributeStageInfo() return 0, 0; end

		effects = { [1] = { attackPower = 56, critTaken = 2.5, healing = 0 }, [7] = {} };
		local player = {
			GetAttributeEffect = function(self, id, effect) return effects[id][effect] or 0; end,
			GetAssignedAttributePoints = function() return 20; end,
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

namespace
{
	/// A player with assigned points for the two attributes of g_stubs. Might has four stages with uneven
	/// thresholds and Luck one, so neither the shipped thresholds nor their number can be hard-coded.
	const char* g_stageStubs = R"lua(
		local stages = {
			[1] = { { 2, 11 }, { 3, 12 }, { 6, 13 }, { 7, 14 } },
			[7] = { { 4, 21 } },
		};
		function GetAttributeStageInfo(id, stage)
			local info = stages[id] and stages[id][stage];
			if not info then return 0, 0; end
			return info[1], info[2];
		end
		gameData = { spells = { GetById = function(self, id) return { id = id, name = "Bonus" .. id }; end } };
		function GetSpellDescription(spell) return "Text" .. spell.id; end

		local formats = {
			ATTRIBUTE_STAGE_TITLE = "Stage %d: %s",
			ATTRIBUTE_STAGE_POINTS = "%d points",
			ATTRIBUTE_STAGE_PROGRESS = "%d of %d",
			ATTRIBUTE_STAGE_REACHED = "%s reached %d",
		};
		function Localize(key) return formats[key] or key; end

		function GameTooltip_Clear() lines = ""; end
		function GameTooltip_AddSpacer() end
		function GameTooltip_AddDualLine(left, right) lines = lines .. left .. "|" .. right .. ";"; end
		function GameTooltip_AnchorToFrame() end
		GameTooltip = { Show = function() end, IsVisible = function() return false; end };
		CharacterFrameModel = { SetUnit = function() end };
		function MenuBarButton_SetBadge() end
		function CharacterWindow_RefreshStats() end

		sounds = 0;
		function PlaySoundEntry() sounds = sounds + 1; end

		points = { [1] = 0, [7] = 0 };
		class = "Warrior";
		local player = {
			GetClass = function() return class; end,
			GetAvailableAttributePoints = function() return 9; end,
			GetAttributeCost = function() return 1; end,
			GetAttributeEffect = function() return 0; end,
			GetAssignedAttributePoints = function(self, id) return points[id]; end,
		};
		function GetUnit() return player; end

		-- What the add button does. The points only rise once the server answers.
		function AddAttributePoint() end
		CharacterWindow_AddAttributeButton_OnEnter = function() end;
		function Click(id) CharacterWindow_AddAttributeClicked({ id = id }); end
		function Update() CharacterWindow_OnAttributeChanged({}); end
		function Assign(id, value) points[id] = value; Update(); end
		function EnterWorld() CharacterWindow_OnEnterWorld({}); end
	)lua";

	std::string StageTooltip(lua_State* state, const int points)
	{
		Run(state, ("points[1] = " + std::to_string(points) + "; CharacterWindow_StatLabel_OnEnter({}, 1);").c_str());
		return Lines(state);
	}

	int Sounds(lua_State* state)
	{
		lua_getglobal(state, "sounds");
		const int result = static_cast<int>(lua_tointeger(state, -1));
		lua_pop(state, 1);
		return result;
	}

	/// The character window with the stage stubs. The chat lines are recorded in `lines`.
	lua_State* NewStageState()
	{
		lua_State* state = NewState(g_characterScript);
		Run(state, g_stageStubs);
		return state;
	}
}

TEST_CASE("The attribute tooltip shows every stage, the active bonuses and the progress", "[attribute_ui][attribute_stages]")
{
	lua_State* state = NewStageState();

	CHECK(StageTooltip(state, 0) == "Might;CHARACTER_STAT_NO_BONUS;"
		"Stage 1: Bonus11|2 points;Text11;Stage 2: Bonus12|3 points;Text12;"
		"Stage 3: Bonus13|6 points;Text13;Stage 4: Bonus14|7 points;Text14;0 of 2;");

	// Exactly on a threshold: the stage is reached and the next one is the goal
	CHECK(StageTooltip(state, 3) == "Might;CHARACTER_STAT_NO_BONUS;"
		"Stage 1: Bonus11|ATTRIBUTE_STAGE_ACTIVE;Text11;Stage 2: Bonus12|ATTRIBUTE_STAGE_ACTIVE;Text12;"
		"Stage 3: Bonus13|6 points;Text13;Stage 4: Bonus14|7 points;Text14;3 of 6;");

	// A later class bonus replaces the one before, the bonus of the first stage stays
	CHECK(StageTooltip(state, 9) == "Might;CHARACTER_STAT_NO_BONUS;"
		"Stage 1: Bonus11|ATTRIBUTE_STAGE_ACTIVE;Text11;Stage 2: Bonus12|ATTRIBUTE_STAGE_REPLACED;"
		"Stage 3: Bonus13|ATTRIBUTE_STAGE_REPLACED;Stage 4: Bonus14|ATTRIBUTE_STAGE_ACTIVE;Text14;ATTRIBUTE_STAGE_MAX;");
	lua_close(state);
}

TEST_CASE("The marks of an attribute row are lit for the reached stages", "[attribute_ui][attribute_stages]")
{
	lua_State* state = NewStageState();
	Run(state, R"lua(
		lit = {};
		local function Mark(index)
			return { Enable = function() lit[index] = "x"; end, Disable = function() lit[index] = "-"; end };
		end
		attributeRows = { { id = 1, stageMarks = { Mark(1), Mark(2), Mark(3), Mark(4) } } };
		function Show(value)
			points[1] = value;
			CharacterWindow_RefreshStageMarks(GetUnit("player"));
			lines = lines .. table.concat(lit) .. ";";
		end
		Show(0); Show(2); Show(5); Show(7); Show(1);
	)lua");
	CHECK(Lines(state) == "----;x---;xx--;xxxx;----;");
	lua_close(state);
}

TEST_CASE("The add buttons pulse in step while a point can be spent on them", "[attribute_ui]")
{
	lua_State* state = NewStageState();
	Run(state, R"lua(
		local costs = { [1] = 1, [7] = 3 };
		function UnitAttributeCost(unit, id) return costs[id]; end

		local function Row(id)
			local row = { id = id };
			row.add = { Enable = function() lines = lines .. "+" .. id; end, Disable = function() lines = lines .. "-" .. id; end };
			row.addGlow = {
				Show = function() lines = lines .. " show" .. id; end,
				Hide = function() lines = lines .. " hide" .. id; end,
				PlayAnimation = function(self, name) lines = lines .. " " .. name .. id; end,
			};
			return row;
		end
		attributeRows = { Row(1), Row(7) };
		function Points(available)
			lines = "";
			CharacterWindow_RefreshAttributeButtons(available);
		end
	)lua");

	Run(state, "Points(0);");
	CHECK(Lines(state) == "-1 hide1-7 hide7");

	Run(state, "Points(1);");
	CHECK(Lines(state) == "+1 show1-7 hide7 Pulse1");

	// A refresh without a change must not start the pulse over
	Run(state, "Points(2);");
	CHECK(Lines(state) == "+1 show1-7 hide7");

	// A button that joins starts together with the others
	Run(state, "Points(3);");
	CHECK(Lines(state) == "+1 show1+7 show7 Pulse1 Pulse7");

	Run(state, "Points(0);");
	CHECK(Lines(state) == "-1 hide1-7 hide7");
	lua_close(state);
}

TEST_CASE("Reaching a stage with an own click is announced exactly once", "[attribute_ui][attribute_stages]")
{
	lua_State* state = NewStageState();
	Run(state, "EnterWorld(); Click(1); Assign(1, 1);");
	CHECK(Lines(state).empty());

	// Several events follow one change of the points
	Run(state, "Click(1); Update(); Assign(1, 2); Update(); Update();");
	CHECK(Lines(state) == "Might reached 1;");
	CHECK(Sounds(state) == 1);

	// Two quick clicks answered at once
	Run(state, "lines = \"\"; Click(1); Click(1); Assign(1, 4); Click(1); Assign(1, 5);");
	CHECK(Lines(state) == "Might reached 2;");
	CHECK(Sounds(state) == 2);

	// Another attribute counts its own points
	Run(state, "lines = \"\"; points[7] = 3; EnterWorld(); Click(7); Assign(7, 4);");
	CHECK(Lines(state) == "Luck reached 1;");
	lua_close(state);
}

TEST_CASE("Points that do not come from an own click announce no stage", "[attribute_ui][attribute_stages]")
{
	lua_State* state = NewStageState();

	SECTION("login, also when the points arrive before or after entering the world")
	{
		Run(state, "Assign(1, 7); EnterWorld(); Update(); Assign(7, 4);");
	}

	SECTION("class change, even with an unanswered click")
	{
		Run(state, "points[1] = 1; EnterWorld(); Click(1); class = \"Mage\"; Assign(1, 7);");
		// The class it changes back to does not inherit the click either
		Run(state, "class = \"Warrior\"; Assign(1, 1); Assign(1, 2);");
	}

	SECTION("reset, even with an unanswered click")
	{
		Run(state, "points[1] = 7; EnterWorld(); Click(1); Assign(1, 0); Assign(1, 2);");
	}

	SECTION("entering another world")
	{
		Run(state, "points[1] = 1; EnterWorld(); Click(1); points[1] = 0; EnterWorld(); Assign(1, 2);");
	}

	CHECK(Lines(state).empty());
	CHECK(Sounds(state) == 0);

	// An own click counts again afterwards, also for a stage that was reached before a reset
	Run(state, "points[1] = 1; EnterWorld(); Click(1); Assign(1, 2);");
	CHECK(Lines(state) == "Might reached 1;");
	lua_close(state);
}

TEST_CASE("The stage texts exist in all locales with the right placeholders", "[attribute_ui][attribute_stages]")
{
	const std::pair<const char*, const char*> keys[] = {
		{ "TITLE", "ds" }, { "POINTS", "d" }, { "ACTIVE", "" }, { "REPLACED", "" }, { "PROGRESS", "dd" },
		{ "MAX", "" }, { "REACHED", "sd" }
	};

	for (const char* locale : { "enUS", "deDE", "frFR", "ruRU" })
	{
		std::ifstream file(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
		REQUIRE(file);
		const std::string content{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
		for (const auto& [key, placeholders] : keys)
		{
			INFO(locale << " " << key);
			const std::string start = std::string("(key = \"ATTRIBUTE_STAGE_") + key + "\", string = \"";
			const auto begin = content.find(start);
			REQUIRE(begin != std::string::npos);
			CHECK(content.find(start, begin + 1) == std::string::npos);

			std::string found;
			for (auto i = begin + start.size(); content[i] != '\n'; ++i)
			{
				if (content[i] == '%')
				{
					found += content[i + 1];
				}
			}
			CHECK(found == placeholders);
		}
	}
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

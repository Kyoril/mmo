// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The small frame next to the target frame that shows whom the target has selected
// (TargetOfTargetFrame.lua), and its switch in the options.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	/// Frames that record what the script does to them, and the units behind the client's unit tokens.
	const char* g_stubs = R"lua(
		local Frame = {};
		Frame.__index = Frame;
		function NewFrame()
			return setmetatable({ visible = true, text = "", props = {}, progress = 0, instant = 0 }, Frame);
		end
		function Frame:Show() self.visible = true; end
		function Frame:Hide() self.visible = false; end
		function Frame:SetText(text) self.text = text; end
		function Frame:SetTruncatedText(text) self.text = text; end
		function Frame:SetProperty(name, value) self.props[name] = value; end
		function Frame:SetProgress(progress) self.progress = progress; end
		function Frame:SetProgressInstant(progress) self.progress = progress; self.instant = self.instant + 1; end

		for _, name in ipairs({ "", "Name", "HealthBar", "Level", "LevelSkull" }) do
			_G["TargetOfTarget" .. (name == "" and "Frame" or name)] = NewFrame();
		end
		TargetOfTargetFrame.visible = false;

		GameUITheme = { Wayfinder = true };
		function Wayfinder_LayoutTargetOfTargetFrame(elite) layoutElite = elite; end

		cvars = {};
		function GetCVar(name) return cvars[name]; end

		units = {};
		function GetUnit(token) return units[token]; end

		targeted = {};
		function TargetUnit(token) table.insert(targeted, token); end

		-- reaction: "hostile", "friendly" or "neutral"
		function MakeUnit(guid, name, level, health, maxHealth, reaction)
			local unit = { guid = guid, name = name, level = level, health = health, maxHealth = maxHealth, reaction = reaction };
			function unit:GetGuidString() return self.guid; end
			function unit:GetName() return self.name; end
			function unit:GetLevel() return self.level; end
			function unit:GetHealth() return self.health; end
			function unit:GetMaxHealth() return self.maxHealth; end
			function unit:IsHostile() return self.reaction == "hostile"; end
			function unit:IsFriendly() return self.reaction == "friendly"; end
			function unit:IsElite() return self.elite == true; end
			return unit;
		end

		function Same(actual, expected)
			if actual ~= expected then
				error("expected " .. tostring(expected) .. ", got " .. tostring(actual), 2);
			end
		end

		-- The player fights a wolf that has another player selected.
		units.player = MakeUnit("1", "Aldric", 10, 100, 100, "friendly");
		units.target = MakeUnit("17379390963465587309", "Forest Wolf", 10, 50, 100, "hostile");
		units.targettarget = MakeUnit("2", "Brynja", 12, 150, 200, "friendly");
	)lua";

	std::string RunFrame(const char* test)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		bool ok = luaL_dostring(state, g_stubs) == LUA_OK;
		// TargetFrame.lua comes first: both frames follow the same level and colour rules.
		for (const char* script : { "TargetFrame.lua", "TargetOfTargetFrame.lua" })
		{
			const std::string path = std::string(MMO_UI_SCRIPT_DIR) + "/" + script;
			ok = ok && luaL_dofile(state, path.c_str()) == LUA_OK;
		}
		ok = ok && luaL_dostring(state, test) == LUA_OK;

		const std::string result = ok ? "ok" : lua_tostring(state, -1);
		lua_close(state);
		return result;
	}
}

TEST_CASE("The target's target is shown with name, level and health", "[target_of_target]")
{
	CHECK(RunFrame(R"lua(
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetFrame.visible, true);
		Same(TargetOfTargetName.text, "Brynja");
		Same(TargetOfTargetLevel.text, "12");
		Same(TargetOfTargetLevelSkull.visible, false);
		Same(TargetOfTargetHealthBar.text, "75%");
		Same(TargetOfTargetHealthBar.progress, 0.75);

		-- The target has the player selected.
		units.targettarget = units.player;
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetName.text, "Aldric");

		-- Name, level and health of the same unit change.
		units.player.name, units.player.level, units.player.health = "Aldrica", 11, 40;
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetName.text, "Aldrica");
		Same(TargetOfTargetLevel.text, "11");
		Same(TargetOfTargetHealthBar.text, "40%");
	)lua") == "ok");
}

TEST_CASE("The target's target is hidden without a unit to show", "[target_of_target]")
{
	CHECK(RunFrame(R"lua(
		local other = units.targettarget;
		local function CheckHidden()
			TargetOfTargetFrame_Update();
			Same(TargetOfTargetFrame.visible, false);
		end
		local function CheckShown()
			TargetOfTargetFrame_Update();
			Same(TargetOfTargetFrame.visible, true);
		end

		-- The target selects nobody, or somebody the client does not know.
		CheckShown();
		units.targettarget = nil;
		CheckHidden();
		units.targettarget = other;
		CheckShown();

		-- The player selects themselves: the target's target would be the player's own selection.
		local wolf = units.target;
		units.target, units.targettarget = units.player, units.player;
		CheckHidden();

		units.target, units.targettarget = wolf, other;
		CheckShown();
		units.target, units.targettarget = nil, nil;
		CheckHidden();
	)lua") == "ok");
}

TEST_CASE("The target's target follows the colour and skull rules of the target frame", "[target_of_target]")
{
	CHECK(RunFrame(R"lua(
		local function CheckUnit(reaction, level, barColor, levelColor, levelText, skull)
			units.targettarget = MakeUnit("3", "Other", level, 100, 100, reaction);
			TargetOfTargetFrame_Update();
			Same(TargetOfTargetHealthBar.props.ProgressColor, barColor);
			Same(TargetOfTargetLevel.props.TextColor, levelColor);
			Same(TargetOfTargetLevel.text, levelText);
			Same(TargetOfTargetLevelSkull.visible, skull);
		end

		CheckUnit("hostile", 10, "FFE17C6D", UNIT_LEVEL_COLOR_EVEN, "10", false);
		CheckUnit("neutral", 13, "FFD6B677", UNIT_LEVEL_COLOR_HARD, "13", false);
		CheckUnit("friendly", 40, "FF76BC93", UNIT_LEVEL_COLOR_FRIENDLY, "40", false);
		CheckUnit("hostile", 20, "FFE17C6D", UNIT_LEVEL_COLOR_IMPOSSIBLE, "", true);

		-- The elite crest of the target needs more room than the plain level diamond.
		Same(layoutElite, false);
		units.target.elite = true;
		TargetOfTargetFrame_Update();
		Same(layoutElite, true);
	)lua") == "ok");
}

TEST_CASE("The health bar of the target's target only animates for the same unit", "[target_of_target]")
{
	CHECK(RunFrame(R"lua(
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetHealthBar.instant, 1);
		units.targettarget.health = 100;
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetHealthBar.instant, 1);
		Same(TargetOfTargetHealthBar.progress, 0.5);

		-- Another unit, even one with the same name and level.
		units.targettarget = MakeUnit("4", "Brynja", 12, 20, 200, "friendly");
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetHealthBar.instant, 2);
		Same(TargetOfTargetHealthBar.progress, 0.1);

		-- The same unit after the frame was hidden.
		local unit = units.targettarget;
		units.targettarget = nil;
		TargetOfTargetFrame_Update();
		unit.health = 200;
		units.targettarget = unit;
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetHealthBar.instant, 3);
	)lua") == "ok");
}

TEST_CASE("A left click selects the shown unit and nothing else", "[target_of_target]")
{
	CHECK(RunFrame(R"lua(
		TargetOfTargetFrame_Update();
		TargetOfTargetFrame_OnClick("RIGHT");
		Same(#targeted, 0);
		TargetOfTargetFrame_OnClick("LEFT");
		Same(#targeted, 1);
		Same(targeted[1], "targettarget");

		-- Replaced or gone since the frame was last updated: the player keeps the target.
		units.targettarget = units.player;
		TargetOfTargetFrame_OnClick("LEFT");
		units.targettarget = nil;
		TargetOfTargetFrame_OnClick("LEFT");
		Same(#targeted, 1);
	)lua") == "ok");
}

TEST_CASE("The target's target is shown by default and can be switched off", "[target_of_target]")
{
	CHECK(RunFrame(R"lua(
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetFrame.visible, true);
		cvars.ShowTargetOfTarget = "0";
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetFrame.visible, false);
		cvars.ShowTargetOfTarget = "1";
		TargetOfTargetFrame_Update();
		Same(TargetOfTargetFrame.visible, true);
	)lua") == "ok");
}

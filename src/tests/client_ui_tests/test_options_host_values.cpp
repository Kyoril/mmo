// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Options that are not console variables: the UI hosting the shared options dialog provides them
// (OptionsHost.values and OptionsHost.actions), and an option it does not provide is not offered.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	/// Frames that accept every call and remember their children and handlers. Any global whose name
	/// starts with "Options" or "ComboBox" and that no script defined is such a frame.
	const char* g_stubs = R"lua(
		local Frame = {};
		local function NewFrame(name)
			return setmetatable({ name = name, children = {}, added = {}, enabled = true }, Frame);
		end
		local methods = {
			Clone = function(self) return NewFrame(self.name); end,
			AddChild = function(self, child) table.insert(self.added, child); end,
			RemoveAllChildren = function(self) self.added = {}; end,
			GetChild = function(self, index)
				self.children[index] = self.children[index] or NewFrame(self.name .. "." .. index);
				return self.children[index];
			end,
			GetChildCount = function() return 0; end,
			GetHeight = function() return 100; end,
			IsVisible = function() return false; end,
			SetText = function(self, text) self.text = text; end,
			SetChecked = function(self, checked) self.checked = checked; end,
			SetEnabled = function(self, enabled) self.enabled = enabled; end,
			SetClickedHandler = function(self, handler) self.click = handler; end,
		};
		Frame.__index = function(_, key) return methods[key] or function() end; end

		setmetatable(_G, { __index = function(globals, key)
			if type(key) == "string" and (key:find("^Options%u") or key:find("^ComboBox")) and key ~= "OptionsHost" then
				local frame = key:find("_") and function() end or NewFrame(key);
				rawset(globals, key, frame);
				return frame;
			end
			return nil;
		end });

		AnchorPoint = setmetatable({}, { __index = function(_, key) return key; end });
		cvars = {};
		function GetCVar(name) return cvars[name]; end
		function SetCVar(name, value) cvars[name] = value; end
		function Localize(key) return key; end
		function GetUIScale() return { x = 1, y = 1 }; end
		function GetKeyBindings() return {}; end
		function SaveBindings() end
		function UnbindKey() end
		function SetBinding() end
		function RunConsoleCommand() end
		function GetDisplayMonitors() return {}; end
		function GetScreenResolutions() return {}; end
		function GetWindowSize() return 1920, 1080; end
		function GetGraphicsPresetValues() return {}; end
		function GetGraphicsHardwareInfo()
			return { gpu = "", videoMemoryMB = 0, integrated = false, recommendedQuality = 2, dynamicResolution = dynamicResolution };
		end

		function Same(actual, expected)
			if actual ~= expected then
				error("expected " .. tostring(expected) .. ", got " .. tostring(actual), 2);
			end
		end
	)lua";

	/// The hosting UI: it offers the tutorial, and the interface category only.
	const char* g_host = R"lua(
		value, writes, available, resets = "1", 0, true, 0;
		OptionsHost.categories = { "Interface" };
		OptionsHost.Show = function() OptionsFrame_OnShow(OptionsFrame); end
		OptionsHost.Hide = function() end
		OptionsHost.HideTooltip = function() end
		OptionsHost.ShowTooltip = function() end

		function OfferTutorial()
			OptionsHost.values = { TutorialEnabled = {
				get = function() return value; end,
				set = function(new) value = new; writes = writes + 1; end,
				isAvailable = function() return available; end,
			} };
			OptionsHost.actions = { TutorialReset = {
				run = function() resets = resets + 1; end,
				isAvailable = function() return available; end,
			} };
		end

		-- The options as the GameUI provides them, with this test's way to show the dialog.
		function LoadGameHost()
			local show, hide = OptionsHost.Show, OptionsHost.Hide;
			GameParent = { AddChild = function() end };
			dofile(gameHostPath);
			OptionsHost.Show, OptionsHost.Hide = show, hide;
			OptionsHost.HideTooltip = function() end
		end

		function Open()
			OptionsFrame_OnLoad(OptionsFrame);
			OptionsHost.Show();
		end

		-- The widget of the row with that label, or nil.
		function Widget(labelKey)
			for _, row in ipairs(OptionsScrollContent.added) do
				if row:GetChild(0).text == labelKey then
					return row:GetChild(1);
				end
			end
			return nil;
		end
	)lua";

	std::string RunChunk(lua_State* state, const char* chunk)
	{
		if (luaL_loadstring(state, chunk) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK)
		{
			return lua_tostring(state, -1);
		}

		return {};
	}

	/// Runs a test against the shipped options script.
	/// @param test Lua code of the test.
	/// @param client Lua code that runs before the options script, for what the client answers while it loads.
	std::string RunOptions(const char* test, const char* client = "")
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		std::string result = RunChunk(state, g_stubs);
		if (result.empty())
		{
			result = RunChunk(state, client);
		}
		lua_pushstring(state, MMO_UI_SCRIPT_DIR "/OptionsHost.lua");
		lua_setglobal(state, "gameHostPath");
		const std::string path = std::string(MMO_UI_SCRIPT_DIR) + "/../SharedUI/OptionsFrame.lua";
		if (result.empty() && (luaL_loadfile(state, path.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK))
		{
			result = lua_tostring(state, -1);
		}
		for (const char* chunk : { g_host, test })
		{
			if (result.empty())
			{
				result = RunChunk(state, chunk);
			}
		}

		lua_close(state);
		return result.empty() ? "ok" : result;
	}
}

TEST_CASE("An option of the host is written on change, kept by Okay and restored by Cancel", "[options]")
{
	CHECK(RunOptions(R"lua(
		OfferTutorial(); Open();
		local toggle = Widget("OPTIONS_TUTORIAL");
		Same(toggle.checked, true);
		toggle.click();
		Same(value, "0"); Same(toggle.checked, false);
		OptionsFrame_Okay(); Same(value, "0");

		OptionsHost.Show();
		Widget("OPTIONS_TUTORIAL").click(); Same(value, "1");
		OptionsFrame_Cancel(); Same(value, "0");
	)lua") == "ok");
}

TEST_CASE("Cancel and Defaults do not write an option of the host that already has the value", "[options]")
{
	CHECK(RunOptions("OfferTutorial(); Open(); OptionsFrame_Cancel(); Same(writes, 0);") == "ok");
	CHECK(RunOptions("OfferTutorial(); Open(); OptionsFrame_Defaults(); Same(writes, 0);") == "ok");
}

TEST_CASE("Defaults switches the tutorial on", "[options]")
{
	CHECK(RunOptions("OfferTutorial(); value = '0'; Open(); OptionsFrame_Defaults(); Same(value, '1');") == "ok");
}

TEST_CASE("Options the host does not provide are not offered", "[options]")
{
	CHECK(RunOptions(R"lua(
		Open();
		assert(Widget("OPTIONS_FAST_LOOT") or #OptionsScrollContent.added > 0, "no options at all");
		Same(Widget("OPTIONS_HEADER_TUTORIAL"), nil);
		Same(Widget("OPTIONS_TUTORIAL"), nil);
		Same(Widget("OPTIONS_TUTORIAL_RESET"), nil);
		OptionsFrame_Defaults(); OptionsFrame_Cancel();
	)lua") == "ok");
}

TEST_CASE("Unavailable options of the host are greyed out and left alone", "[options]")
{
	CHECK(RunOptions(R"lua(
		OfferTutorial(); available = false; value = "0"; Open();
		Same(Widget("OPTIONS_TUTORIAL").enabled, false);
		Same(Widget("OPTIONS_TUTORIAL_RESET").enabled, false);
		OptionsFrame_Defaults(); OptionsFrame_Cancel();
		Same(writes, 0);
	)lua") == "ok");
}

TEST_CASE("Loot into realm bags is off by default and can be chosen once there is a realm bag slot", "[options]")
{
	CHECK(RunOptions(R"lua(
		local slots, enabled = 0, false;
		GetNumRealmBagSlots = function() return slots; end
		IsLootToRealmBags = function() return enabled; end
		SetLootToRealmBags = function(new) enabled = new; end
		IsTutorialStateKnown = function() return false; end
		IsTutorialEnabled = IsTutorialStateKnown;
		LoadGameHost(); Open();
		Same(Widget("OPTIONS_LOOT_TO_REALM_BAGS").enabled, false);
		Same(Widget("OPTIONS_LOOT_TO_REALM_BAGS").checked, false);
		OptionsFrame_Okay();

		slots = 1; OptionsHost.Show();
		Widget("OPTIONS_LOOT_TO_REALM_BAGS").click(); Same(enabled, true);
		OptionsFrame_Defaults(); Same(enabled, false);
	)lua") == "ok");
}

TEST_CASE("A button runs its action, and Cancel does not undo what that changed", "[options]")
{
	CHECK(RunOptions(R"lua(
		OfferTutorial(); value = "0"; Open();
		Widget("OPTIONS_TUTORIAL_RESET").click(); Same(resets, 1);

		value = "1";  -- the reset switches the tutorial on
		OptionsFrame_HostValueReplaced("TutorialEnabled");
		Same(Widget("OPTIONS_TUTORIAL").checked, true);
		OptionsFrame_Cancel(); Same(value, "1");
	)lua") == "ok");
}

TEST_CASE("The target's target is an interface option that is on by default", "[options][target_of_target]")
{
	CHECK(RunOptions(R"lua(
		Open();
		local toggle = Widget("OPTIONS_SHOW_TARGET_OF_TARGET");
		assert(toggle, "option missing");
		Same(toggle.checked, true);
		toggle.click(); Same(cvars.ShowTargetOfTarget, "0");
		OptionsFrame_Okay(); Same(cvars.ShowTargetOfTarget, "0");
		OptionsHost.Show(); OptionsFrame_Defaults(); Same(cvars.ShowTargetOfTarget, "1");
	)lua") == "ok");
}

TEST_CASE("Defaults leaves the dynamic resolution as the client starts with it", "[options][dynamic_resolution]")
{
	// The client says whether it is on by default: on Windows it is, on macOS it is not. An older client says nothing.
	const char* const test = R"lua(
		OptionsHost.categories = { "Graphics" };
		cvars.gxTargetFpsEnabled = saved;
		Open(); OptionsFrame_Defaults();
		Same(cvars.gxTargetFpsEnabled, expected);
		Same(cvars.gxTargetFps, "60");
	)lua";

	CHECK(RunOptions(test, "dynamicResolution, saved, expected = true, '1', '1';") == "ok");
	CHECK(RunOptions(test, "dynamicResolution, saved, expected = true, '0', '1';") == "ok");
	CHECK(RunOptions(test, "dynamicResolution, saved, expected = false, '1', '0';") == "ok");
	CHECK(RunOptions(test, "dynamicResolution, saved, expected = nil, '1', '0';") == "ok");
}

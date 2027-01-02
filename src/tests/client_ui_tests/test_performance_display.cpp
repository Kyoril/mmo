// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Runs the shipped script of the performance display against a minimal UI.

#include "catch.hpp"
#include "deps/lua/lua.hpp"

#include <string>

namespace
{
	const char* const environment = R"lua(
		local function NewFrame()
			local frame = { visible = false, text = "", props = {}, width = 0 };
			function frame:Show() self.visible = true; end
			function frame:Hide() self.visible = false; end
			function frame:IsVisible() return self.visible; end
			function frame:SetText(text) self.text = text; end
			function frame:GetTextWidth() return 10 * #self.text; end
			function frame:SetWidth(width) self.width = width; end
			function frame:SetProperty(name, value) self.props[name] = value; end
			function frame:SetAnchor() end
			return frame;
		end
		for _, name in ipairs({ "Frame", "Text", "Dot", "Received", "ReceivedArrow", "Sent", "SentArrow" }) do
			_G["PerformanceDisplay" .. name] = NewFrame();
		end
		GameTooltip = NewFrame();
		AnchorPoint = {};
		function Traffic()
			Same(PerformanceDisplayReceivedArrow.visible, PerformanceDisplayReceived.visible);
			return PerformanceDisplayReceived.visible and (PerformanceDisplayReceived.text .. " in " .. PerformanceDisplaySent.text .. " out") or "";
		end

		cvars = { PerformanceDisplay = "1", PerformanceShowFps = "1", PerformanceShowLatency = "1", PerformanceShowTraffic = "1" };
		function GetCVar(name) return cvars[name]; end
		local texts = { PERFORMANCE_FPS_FORMAT = "%d FPS", PERFORMANCE_MS_FORMAT = "%s ms", PERFORMANCE_RATE_FORMAT = "%s KB/s", PERFORMANCE_DECIMAL_SEPARATOR = "," };
		function Localize(key) return texts[key] or key; end

		network = { 24, 31, 1, 14540, 1843 };
		function GetNetworkStatistics() return table.unpack(network); end
		function SetNetworkMeasuring(enabled) measuring = enabled; end

		lines = {};
		function GameTooltip_Clear() lines = {}; end
		function GameTooltip_AddLine(text) end
		function GameTooltip_AddDualLine(left, right) lines[left] = right; end
		function GameTooltip_AnchorToFrame() end

		function Frames(count, elapsed)
			for _ = 1, count do PerformanceDisplay_OnUpdate(PerformanceDisplayFrame, elapsed); end
		end
		function Same(actual, expected)
			assert(actual == expected, "expected " .. tostring(expected) .. ", got " .. tostring(actual));
		end
	)lua";

	std::string RunDisplay(const std::string& code)
	{
		lua_State* state = luaL_newstate();
		luaL_openlibs(state);
		const bool succeeded = luaL_dostring(state, environment) == LUA_OK &&
			luaL_dofile(state, (std::string(MMO_UI_SCRIPT_DIR) + "/PerformanceDisplay.lua").c_str()) == LUA_OK &&
			luaL_dostring(state, code.c_str()) == LUA_OK;
		const char* error = succeeded ? nullptr : lua_tostring(state, -1);
		const std::string result = succeeded ? "ok" : (error ? error : "unknown error");
		lua_close(state);
		return result;
	}
}

TEST_CASE("The performance display shows what is switched on", "[performance_display]")
{
	CHECK(RunDisplay(R"lua(
		PerformanceDisplay_UpdateSettings();
		Same(measuring, true); Same(PerformanceDisplayFrame.visible, true);
		Frames(64, 1 / 128);
		Same(PerformanceDisplayText.text, "128 FPS    24 / 31 ms"); Same(Traffic(), "14,2 in 1,8 KB/s out");

		cvars.PerformanceShowFps = "0"; cvars.PerformanceShowTraffic = "0";
		PerformanceDisplay_UpdateSettings();
		Same(PerformanceDisplayText.text, "24 / 31 ms"); Same(Traffic(), "");

		-- The dot and its tooltip stay without any text.
		cvars.PerformanceShowLatency = "0";
		PerformanceDisplay_UpdateSettings();
		Same(PerformanceDisplayText.text, ""); Same(PerformanceDisplayFrame.visible, true); Same(PerformanceDisplayFrame.width, 30);
		PerformanceDisplay_OnEnter(PerformanceDisplayFrame);
		Same(lines.PERFORMANCE_FRAME_RATE, "128 FPS"); Same(lines.PERFORMANCE_FRAME_TIME, "7,8 ms");
		Same(lines.PERFORMANCE_REALM, "24 ms"); Same(lines.PERFORMANCE_NODE, "31 ms");
		Same(lines.PERFORMANCE_RECEIVED, "14,2 KB/s"); Same(lines.PERFORMANCE_SENT, "1,8 KB/s");

		cvars.PerformanceDisplay = "0";
		PerformanceDisplay_UpdateSettings();
		Same(measuring, false); Same(PerformanceDisplayFrame.visible, false); Same(GameTooltip.visible, false);
	)lua") == "ok");
}

TEST_CASE("The performance display tells missing servers from slow ones", "[performance_display]")
{
	CHECK(RunDisplay(R"lua(
		PerformanceDisplay_UpdateSettings();
		local function Color() PerformanceDisplay_OnEnter(PerformanceDisplayFrame); return PerformanceDisplayDot.props.GlyphTint; end
		local good = Color();
		network[2] = 180; local fair = Color();
		network[1] = 700; local bad = Color();
		assert(good ~= fair and fair ~= bad and good ~= bad, "three colours expected");

		network = { -1, -1, 2, 0, 0 };
		local unknown = Color();
		assert(unknown ~= good and unknown ~= fair and unknown ~= bad, "a colour of its own expected");
		Same(lines.PERFORMANCE_REALM, "PERFORMANCE_MEASURING"); Same(lines.PERFORMANCE_NODE_THROUGH_REALM, "PERFORMANCE_MEASURING");
		Same(PerformanceDisplayText.text, "- / - ms"); Same(Traffic(), "0,0 in 0,0 KB/s out");

		network[3] = 0; Color();
		Same(lines.PERFORMANCE_NODE, "PERFORMANCE_NOT_CONNECTED");
	)lua") == "ok");
}

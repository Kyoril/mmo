// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The cooldown of usable items on the slots of the inventory, the bank and the character window, which all share
// InventoryItemButtonTemplate.

#include "catch.hpp"

#include <fstream>
#include <iterator>
#include <string>

#include "lua/lua.hpp"

namespace
{
	/// Slot 23 holds a stack of potions (use spell 15, a minute of cooldown). The own cooldown of each spell and the
	/// global cooldown are what the test puts into ownCooldowns and globalCooldown.
	const char* g_stubs = R"lua(
		spells = { [15] = { id = 15, cooldown = 60000 }, [16] = { id = 16, cooldown = 1500 }, [17] = { id = 17, cooldown = 60000 } };
		ownCooldowns = {};
		globalCooldown = 0;

		function GetSpellOwnCooldownRemaining(id) return ownCooldowns[id] and ownCooldowns[id].remaining or 0; end
		function GetSpellOwnCooldownDuration(id) return ownCooldowns[id] and ownCooldowns[id].duration or 0; end
		function GetSpellEffectiveCooldown(id) return spells[id].cooldown; end
		function IsSpellOnCooldown(id) return ownCooldowns[id] ~= nil or globalCooldown > 0; end
		function GetSpellCooldownRemaining(id) return math.max(GetSpellOwnCooldownRemaining(id), globalCooldown); end
		function GetSpellCooldownProgress(id) return IsSpellOnCooldown(id) and 0 or 1; end

		-- useSpells: list of { spell id, trigger type }.
		function MakeItem(count, useSpells)
			return {
				GetIcon = function() return "icon"; end,
				GetStackCount = function() return count; end,
				IsUsable = function() return true; end,
				GetQuality = function() return 1; end,
				GetSpell = function(self, index) return useSpells[index + 1] and spells[useSpells[index + 1][1]]; end,
				GetSpellTriggerType = function(self, index) return useSpells[index + 1] and useSpells[index + 1][2]; end,
			};
		end
		slots = { [23] = MakeItem(5, { { 15, "ON_USE" } }) };
		function GetInventorySlotItem(unit, slot) return slots[slot]; end

		local function MakeFrame()
			local frame = { visible = false, text = "", properties = {}, children = {} };
			function frame:Show() self.visible = true; end
			function frame:Hide() self.visible = false; end
			function frame:SetText(text) self.text = text; end
			function frame:GetText() return self.text; end
			function frame:SetProperty(name, value) self.properties[name] = value; end
			function frame:GetProperty(name) return self.properties[name]; end
			function frame:SetProgress(progress) self.progress = progress; end
			function frame:GetChild(index) return self.children[index + 1]; end
			return frame;
		end
		function MakeButton(slot)
			local button = MakeFrame();
			button.id = slot;
			button.children = { MakeFrame(), MakeFrame(), MakeFrame() };
			return button;
		end

		-- What the player sees on a slot: "" without a cooldown, otherwise progress, time, colour and stack count.
		function Shown(button)
			InventoryItemButton_OnUpdate(button, 0.1);
			local sweep, text, count = table.unpack(button.children);
			assert(sweep.visible == text.visible and sweep.visible == count.visible, "sweep, time and count belong together");
			if not sweep.visible then
				return "";
			end
			return string.format("%.2f %s %s %s", sweep.progress, text.text, text.properties.TextColor, count.text);
		end
		function CheckShown(button, expected)
			local shown = Shown(button);
			assert(shown == expected, "shown: '" .. shown .. "', expected: '" .. expected .. "'");
		end
		button = MakeButton(23);
	)lua";

	std::string ReadUiFile(const std::string& name)
	{
		std::ifstream file(std::string(MMO_UI_SCRIPT_DIR) + "/" + name);
		REQUIRE(file);
		return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	}

	/// The part of a layout file from a frame's opening tag to the next closing one.
	std::string GetFrameXml(const std::string& xml, const std::string& name, const size_t from = 0)
	{
		const size_t start = xml.find("<Frame name=\"" + name + "\"", from);
		REQUIRE(start != std::string::npos);
		return xml.substr(start, xml.find("</Frame>", start) - start);
	}

	/// Runs a chunk with the shipped scripts of the action bar and the inventory buttons. Its asserts decide.
	/// @returns An empty string, or the first error.
	std::string Run(const char* chunk)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		bool failed = luaL_loadstring(state, g_stubs) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;
		for (const char* script : { "ActionBar.lua", "InventoryButton.lua" })
		{
			const std::string path = std::string(MMO_UI_SCRIPT_DIR) + "/" + script;
			failed = failed || luaL_loadfile(state, path.c_str()) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;
		}
		failed = failed || luaL_loadstring(state, chunk) != LUA_OK || lua_pcall(state, 0, 0, 0) != LUA_OK;

		std::string error;
		if (failed)
		{
			error = lua_tostring(state, -1);
		}
		lua_close(state);
		return error;
	}
}

TEST_CASE("Inventory_Slot_Shows_The_Cooldown_Like_The_Action_Bar", "[inventory_cooldown]")
{
	CHECK(Run(R"lua(
		CheckShown(button, "");

		ownCooldowns[15] = { remaining = 60, duration = 60 };
		CheckShown(button, "0.00 1m FFFFF6E0 5");
		ownCooldowns[15] = { remaining = 90, duration = 120 };
		CheckShown(button, "0.25 2m FFFFF6E0 5");
		ownCooldowns[15] = { remaining = 29.4, duration = 60 };
		CheckShown(button, "0.51 30 FFFFF6E0 5");
		ownCooldowns[15] = { remaining = 1.5, duration = 60 };
		CheckShown(button, "0.97 1.5 FFFFC34D 5");

		ownCooldowns[15] = nil;
		CheckShown(button, "");
	)lua") == "");
}

TEST_CASE("Inventory_Slot_Ignores_The_Global_Cooldown", "[inventory_cooldown]")
{
	CHECK(Run(R"lua(
		globalCooldown = 1.5;
		CheckShown(button, "");

		-- It does not reset the display of a longer cooldown either.
		ownCooldowns[15] = { remaining = 30, duration = 60 };
		CheckShown(button, "0.50 30 FFFFF6E0 5");
		ownCooldowns[15] = { remaining = 0.5, duration = 60 };
		CheckShown(button, "0.99 0.5 FFFFC34D 5");

		-- A spell whose own cooldown is as short as the global one stays quiet, too.
		slots[23] = MakeItem(1, { { 16, "ON_USE" } });
		ownCooldowns[16] = { remaining = 1.5, duration = 1.5 };
		CheckShown(button, "");
	)lua") == "");
}

TEST_CASE("Inventory_Slot_Shows_The_Rest_Of_A_Long_Cooldown_After_A_Login", "[inventory_cooldown]")
{
	// The server reports only what is left, so the client knows 1.2 seconds as the whole duration.
	CHECK(Run(R"lua(
		ownCooldowns[15] = { remaining = 1.2, duration = 1.2 };
		CheckShown(button, "0.00 1.2 FFFFC34D 5");
	)lua") == "");
}

TEST_CASE("Inventory_Cooldown_Belongs_To_The_Item_Not_To_The_Slot", "[inventory_cooldown]")
{
	CHECK(Run(R"lua(
		local other = MakeButton(24);
		ownCooldowns[15] = { remaining = 30, duration = 60 };
		CheckShown(button, "0.50 30 FFFFF6E0 5");
		CheckShown(other, "");

		-- Split, then moved, then used up.
		slots[23], slots[24] = MakeItem(3, { { 15, "ON_USE" } }), MakeItem(2, { { 15, "ON_USE" } });
		CheckShown(button, "0.50 30 FFFFF6E0 3");
		CheckShown(other, "0.50 30 FFFFF6E0 2");
		slots[23], slots[24] = nil, MakeItem(1, { { 15, "ON_USE" } });
		CheckShown(button, "");
		CheckShown(other, "0.50 30 FFFFF6E0 ");
		slots[24] = nil;
		CheckShown(other, "");
	)lua") == "");
}

TEST_CASE("Inventory_Slot_Shows_Only_The_Cooldown_Of_The_Use_Spell", "[inventory_cooldown]")
{
	CHECK(Run(R"lua(
		ownCooldowns[17] = { remaining = 30, duration = 60 };
		slots[23] = MakeItem(1, {});
		CheckShown(button, "");
		slots[23] = MakeItem(1, { { 17, "ON_EQUIP" } });
		CheckShown(button, "");

		-- A trinket with an equip effect in front of its use effect.
		slots[23] = MakeItem(1, { { 17, "ON_EQUIP" }, { 15, "ON_USE" } });
		CheckShown(button, "");
		ownCooldowns[15] = { remaining = 45, duration = 60 };
		CheckShown(button, "0.25 45 FFFFF6E0 ");
	)lua") == "");
}

TEST_CASE("Inventory_Slot_Has_The_Sweep_Of_The_Action_Bar", "[inventory_cooldown]")
{
	// The dark overlay that turns like a clock hand: the client draws it for this frame type and material.
	const std::string slot = GetFrameXml(ReadUiFile("InventoryButton.xml"), "InventoryItemCooldown");
	const std::string action = GetFrameXml(ReadUiFile("ActionBarButton.xml"), "Cooldown");
	for (const char* line : {
		"type=\"Cooldown\"",
		"<Property name=\"Material\" value=\"Interface/Cooldown_Instance.hmi\" />",
		"<Anchor point=\"TOP\" offset=\"10\" />",
		"<Anchor point=\"LEFT\" offset=\"10\" />",
		"<Anchor point=\"BOTTOM\" offset=\"-10\" />",
		"<Anchor point=\"RIGHT\" offset=\"-10\" />" })
	{
		INFO("Line: " << line);
		CHECK(action.find(line) != std::string::npos);
		CHECK(slot.find(line) != std::string::npos);
	}
}

TEST_CASE("Inventory_Cooldown_Frames_Let_The_Mouse_Through", "[inventory_cooldown]")
{
	// They lie on top of the button. Without this, clicks, drags, drops and the tooltip would stop at them.
	const std::string xml = ReadUiFile("InventoryButton.xml");

	size_t position = 0;
	for (const char* name : { "InventoryItemCooldown", "InventoryItemCooldownText", "InventoryItemCooldownCount" })
	{
		INFO("Frame: " << name);
		// In the order of the child indices InventoryButton.lua uses.
		position = xml.find("<Frame name=\"" + std::string(name) + "\"", position);
		REQUIRE(position != std::string::npos);
		const std::string frame = GetFrameXml(xml, name, position);
		CHECK(frame.find("<Property name=\"MousePassThrough\" value=\"true\" />") != std::string::npos);
	}
}

// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "catch.hpp"

#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include "lua/lua.hpp"

namespace
{
	/// The shipped UI script under test.
	const std::string g_tooltipScriptPath = std::string(MMO_UI_SCRIPT_DIR) + "/GameTooltip.lua";

	/// Frame stand-ins, the game data an item tooltip reads and builders for both kinds of items a
	/// tooltip is filled with. The ids are those of item_subclasses.data and proficiencies.data.
	const char* g_stubs = R"lua(
		lines = {};

		local function NewFrame()
			local frame = {};
			function frame:SetHeight(height) end
			function frame:SetWidth(width) end
			function frame:GetWidth() return 540; end
			function frame:GetHeight() return 32; end
			function frame:SetOpacity(opacity) end
			function frame:GetOpacity(inherited) return 1.0; end
			function frame:GetRect() return { left = 0, top = 0, right = 540, bottom = 200 }; end
			function frame:GetParent() return self; end
			function frame:ClearAnchors() end
			function frame:SetAnchor(...) end
			function frame:Show() self.visible = true; end
			function frame:Hide() self.visible = false; end
			function frame:IsVisible() return self.visible == true; end
			function frame:RemoveAllChildren() lines = {}; end
			return frame;
		end

		for _, name in ipairs({ "GameTooltip", "ItemCompareTooltip", "ItemRefTooltip" }) do
			_G[name] = NewFrame();
			_G[name .. "Lines"] = NewFrame();
			_G[name .. "MoneyFrame"] = NewFrame();
			_G[name .. "MoneyText"] = NewFrame();
		end
		TooltipMoneyFrame = NewFrame();
		TooltipMoneyText = NewFrame();

		AnchorPoint = { LEFT = 0, TOP = 1 };
		ItemQualityColors = { [1] = "FFFFFFFF" };
		INVENTORY_TYPE_NONEQUIP = "NON_EQUIP";
		INVENTORY_TYPE_BAG = "BAG";

		local function NewData(entries)
			return { GetById = function(self, id) return entries[id]; end };
		end

		gameData = {
			spells = NewData({}),
			proficiencies = NewData({
				[2] = { name = "Cloth" }, [3] = { name = "Leather" }, [4] = { name = "Mail" },
				[5] = { name = "Plate" }, [6] = { name = "One-Handed Sword" }, [7] = { name = "Two-Handed Sword" },
				[8] = { name = "One-Handed Mace" }, [9] = { name = "Two-Handed Mace" },
				[10] = { name = "One-Handed Axe" }, [11] = { name = "Two-Handed Axe" }, [12] = { name = "Stave" },
				[13] = { name = "Dagger" }, [14] = { name = "Shield" }, [15] = { name = "Spear" },
				[99] = { name = "New Proficiency" },
			}),
			itemSubclasses = NewData({
				[1] = { requiredproficiency = 6 }, [9] = { requiredproficiency = 14 },
				[10] = { requiredproficiency = 2 }, [11] = { requiredproficiency = 3 },
				[12] = { requiredproficiency = 4 }, [13] = { requiredproficiency = 5 },
			}),
		};

		known = {};
		player = {};
		function player:GetLevel() return 60; end
		function player:HasProficiency(id) return known[id] == true; end

		function GetUnit(name) return player; end
		function Localize(key) return key; end
		function GetUIScale() return { x = 1, y = 1 }; end
		function IsAltKeyDown() return true; end
		function GetComparisonInventorySlot(inventoryType, index) return index == 0 and 0 or -1; end
		function GetInventorySlotItem(unit, slot) return equippedItem; end

		-- An item template, which vendors, loot, quests, chat links and recipes show.
		function NewTemplate(inventoryType, subClassId, proficiency)
			local item = {
				name = "Item", quality = 1, bonding = 0, inventoryType = inventoryType,
				minDamage = 0, maxDamage = 0, dps = 0, attackSpeed = 0, bagSlots = 0,
				armor = 0, block = 0, subClassId = subClassId, proficiency = proficiency,
				requiredLevel = 0, startQuestId = 0, description = "", maxDurability = 0,
			};
			function item:GetSpellId(index) return 0; end
			return item;
		end

		-- An item instance, which the inventory, the equipment and the comparison show.
		function NewInstance(inventoryType, subClassId, proficiency)
			local values = {
				GetName = "Item", GetQuality = 1, IsBound = false, GetBonding = 0,
				GetInventoryType = inventoryType, GetMinDamage = 0, GetMaxDamage = 0, GetBagSlots = 0,
				GetArmor = 0, GetBlock = 0, GetSubClassId = subClassId, GetProficiency = proficiency,
				GetRequiredLevel = 0, GetStartQuestId = 0, GetDescription = "", GetMaxDurability = 0,
				GetSellPrice = 0, IsSameItem = false,
			};
			local item = {};
			for name, value in pairs(values) do
				item[name] = function(self) return value; end;
			end
			function item:GetSpell(index) return nil; end
			return item;
		end
	)lua";

	/// Records the lines instead of building frames: "left[color]", or
	/// "left[color]<>right[color]" for a line with a right-aligned part.
	const char* g_recorder = R"lua(
		local function Part(text, color)
			return tostring(text) .. (color and "[" .. color .. "]" or "");
		end

		function GameTooltip_AddLine(line, alignment, color, role)
			if (role ~= "title" and role ~= "note") then
				lines[#lines + 1] = Part(line, color);
			end
		end
		function GameTooltip_AddDualLine(left, right, leftColor, rightColor, role)
			lines[#lines + 1] = Part(left, leftColor) .. "<>" .. Part(right, rightColor);
		end
		function GameTooltip_AddItemStatLines(item) end

		function TemplateLines(...)
			GameTooltip_SetItemTemplate(NewTemplate(...));
			return table.concat(lines, "|");
		end

		-- Both kinds of items have to read the same.
		function ItemLines(...)
			local template = TemplateLines(...);
			GameTooltip_SetItem(NewInstance(...));
			local instance = table.concat(lines, "|");
			if (template ~= instance) then
				return "template: " .. template .. " instance: " .. instance;
			end
			return template;
		end
	)lua";

	/// Lua state with the shipped tooltip script, closed when the test ends.
	class TooltipState final
	{
	public:
		TooltipState()
			: m_state(luaL_newstate())
		{
			REQUIRE(m_state != nullptr);
			luaL_openlibs(m_state);
			Check(luaL_loadstring(m_state, g_stubs));
			Check(luaL_loadfile(m_state, g_tooltipScriptPath.c_str()));
			Check(luaL_loadstring(m_state, g_recorder));
		}

		~TooltipState()
		{
			lua_close(m_state);
		}

		TooltipState(const TooltipState&) = delete;
		TooltipState& operator=(const TooltipState&) = delete;

		/// Runs a chunk which returns one string, or returns "error: <message>" when it failed.
		std::string Eval(const char* chunk)
		{
			const bool failed = luaL_loadstring(m_state, chunk) != LUA_OK || lua_pcall(m_state, 0, 1, 0) != LUA_OK;
			const char* text = lua_tostring(m_state, -1);
			const std::string result = std::string(failed ? "error: " : "") + (text ? text : "");
			lua_pop(m_state, 1);
			return result;
		}

	private:
		/// Runs the chunk just loaded.
		void Check(const int loadResult)
		{
			if (loadResult != LUA_OK || lua_pcall(m_state, 0, 0, 0) != LUA_OK)
			{
				FAIL(lua_tostring(m_state, -1));
			}
		}

	private:
		lua_State* m_state;
	};

	std::string ReadFile(const std::string& path)
	{
		std::ifstream file(path, std::ios::binary);
		REQUIRE(file.is_open());
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}
}

TEST_CASE("ItemTooltip_Shows_Armor_Type_Beside_The_Slot", "[item_tooltip]")
{
	TooltipState state;
	state.Eval("known = { [2] = true, [3] = true, [4] = true, [5] = true };");

	CHECK(state.Eval("return ItemLines('CHEST', 10, 2);") == "CHEST<>ARMOR_TYPE_CLOTH");
	CHECK(state.Eval("return ItemLines('CHEST', 11, 3);") == "CHEST<>ARMOR_TYPE_LEATHER");
	CHECK(state.Eval("return ItemLines('CHEST', 12, 4);") == "CHEST<>ARMOR_TYPE_MAIL");
	CHECK(state.Eval("return ItemLines('CHEST', 13, 5);") == "CHEST<>ARMOR_TYPE_PLATE");

	// Cloaks and shirts are cloth in the data and say so.
	CHECK(state.Eval("return ItemLines('CLOAK', 10, 2);") == "CLOAK<>ARMOR_TYPE_CLOTH");
	CHECK(state.Eval("return ItemLines('BODY', 10, 2);") == "BODY<>ARMOR_TYPE_CLOTH");
}

TEST_CASE("ItemTooltip_Armor_Type_Is_Red_Instead_Of_A_Requirement_Line", "[item_tooltip]")
{
	TooltipState state;
	state.Eval("known = { [2] = true };");

	// Only the armor type is red, and no line repeats the requirement.
	CHECK(state.Eval("return ItemLines('CHEST', 12, 4);") == "CHEST<>ARMOR_TYPE_MAIL[FFFF2020]");
}

TEST_CASE("ItemTooltip_Keeps_The_Requirement_Line_For_Another_Proficiency", "[item_tooltip]")
{
	TooltipState state;

	// Leather armor which asks for the shield proficiency instead of the one of its armor type.
	state.Eval("known = { [3] = true };");
	CHECK(state.Eval("return ItemLines('CHEST', 11, 14);") == "CHEST<>ARMOR_TYPE_LEATHER|REQUIRES: SHIELD[FFFF2020]");

	state.Eval("known = { [3] = true, [14] = true };");
	CHECK(state.Eval("return ItemLines('CHEST', 11, 14);") == "CHEST<>ARMOR_TYPE_LEATHER");
}

TEST_CASE("ItemTooltip_Without_Armor_Type_Is_Unchanged", "[item_tooltip]")
{
	TooltipState state;

	CHECK(state.Eval("return ItemLines('WEAPON', 1, 6);") == "WEAPON|REQUIRES: ONE_HANDED_SWORD[FFFF2020]");
	CHECK(state.Eval("return ItemLines('SHIELD', 9, 14);") == "SHIELD|REQUIRES: SHIELD[FFFF2020]");
	CHECK(state.Eval("return ItemLines('FINGER', 0, 0);") == "FINGER");
}

TEST_CASE("ItemTooltip_Requirement_Line_Names_The_Proficiency_In_The_Players_Language", "[item_tooltip]")
{
	// The proficiency data only holds English names, so the line has to use localized texts.
	const std::pair<int, const char*> proficiencies[] = {
		{ 2, "ARMOR_TYPE_CLOTH" }, { 3, "ARMOR_TYPE_LEATHER" }, { 4, "ARMOR_TYPE_MAIL" }, { 5, "ARMOR_TYPE_PLATE" },
		{ 6, "ONE_HANDED_SWORD" }, { 7, "TWO_HANDED_SWORD" }, { 8, "ONE_HANDED_MACE" }, { 9, "TWO_HANDED_MACE" },
		{ 10, "ONE_HANDED_AXE" }, { 11, "TWO_HANDED_AXE" }, { 12, "STAFF" }, { 13, "DAGGER" },
		{ 14, "SHIELD" }, { 15, "SPEAR" },
	};

	TooltipState state;
	for (const auto& [id, key] : proficiencies)
	{
		const std::string chunk = "return ItemLines('SLOT', 0, " + std::to_string(id) + ");";
		CHECK(state.Eval(chunk.c_str()) == std::string("SLOT|REQUIRES: ") + key + "[FFFF2020]");

		for (const char* locale : { "deDE", "enUS", "frFR", "ruRU" })
		{
			const std::string content = ReadFile(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
			INFO(locale << " " << key);
			CHECK(content.find(std::string("(key = \"") + key + "\", string = \"") != std::string::npos);
		}
	}

	// A proficiency without a text of its own still shows its name from the data.
	CHECK(state.Eval("return ItemLines('SLOT', 0, 99);") == "SLOT|REQUIRES: New Proficiency[FFFF2020]");
}

TEST_CASE("ItemTooltip_Comparison_Shows_Armor_Type", "[item_tooltip]")
{
	TooltipState state;

	CHECK(state.Eval(R"lua(
		equippedItem = NewInstance('CHEST', 11, 3);
		GameTooltip_SetItemTemplate(NewTemplate('CHEST', 12, 4));
		lines = {};
		GameTooltip_UpdateComparison();
		return table.concat(lines, "|");
	)lua") == "CHEST<>ARMOR_TYPE_LEATHER[FFFF2020]");
}

TEST_CASE("ItemTooltip_Armor_Types_Are_Named_In_All_Locales", "[item_tooltip]")
{
	const auto hasText = [](const char* locale, const std::string& key, const std::string& text)
	{
		const std::string content = ReadFile(std::string(MMO_CLIENT_LOCALES_DIR) + "/Locale_" + locale + "/Localization.txt");
		const std::string entry = "(key = \"" + key + "\", string = \"";
		const size_t position = content.find(entry);
		INFO(locale << " " << key);
		REQUIRE(position != std::string::npos);
		CHECK(content.find(entry, position + 1) == std::string::npos);
		if (!text.empty())
		{
			CHECK(content.compare(position + entry.size(), text.size() + 1, text + "\"") == 0);
		}
	};

	hasText("deDE", "ARMOR_TYPE_CLOTH", "Stoff");
	hasText("deDE", "ARMOR_TYPE_LEATHER", "Leder");
	hasText("deDE", "ARMOR_TYPE_MAIL", "Kette");
	hasText("deDE", "ARMOR_TYPE_PLATE", "Platte");
	hasText("enUS", "ARMOR_TYPE_CLOTH", "Cloth");
	hasText("enUS", "ARMOR_TYPE_LEATHER", "Leather");
	hasText("enUS", "ARMOR_TYPE_MAIL", "Mail");
	hasText("enUS", "ARMOR_TYPE_PLATE", "Plate");
	hasText("frFR", "ARMOR_TYPE_CLOTH", "Tissu");
	hasText("frFR", "ARMOR_TYPE_LEATHER", "Cuir");
	hasText("frFR", "ARMOR_TYPE_MAIL", "Mailles");
	hasText("frFR", "ARMOR_TYPE_PLATE", "Plaques");
	hasText("ruRU", "ARMOR_TYPE_CLOTH", "");
	hasText("ruRU", "ARMOR_TYPE_LEATHER", "");
	hasText("ruRU", "ARMOR_TYPE_MAIL", "");
	hasText("ruRU", "ARMOR_TYPE_PLATE", "");
}

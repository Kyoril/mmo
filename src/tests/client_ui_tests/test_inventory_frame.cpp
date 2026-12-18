// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The sort button and the split dialog of the inventory window: what they ask the client to do, and
// that they let go of everything that remembers an item by its slot.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	const char* g_inventoryStubs = R"lua(
		calls = "";
		local function record(text) calls = calls .. text .. ";"; end

		item = { id = 7, count = 5 };
		freeSlot = 30;
		dialogShown = false;

		function GetInventorySlotItem(unit, slot)
			return item and {
				GetId = function(self) return item.id; end,
				GetName = function(self) return "Cloth"; end,
				GetStackCount = function(self) return item.count; end,
			} or nil;
		end

		StaticDialog = {
			which = nil,
			editBox = { SetText = function(self, text) record("edit " .. text); end },
			IsVisible = function(self) return dialogShown; end,
		};
		function StaticDialog_Show(which) StaticDialog.which = which; dialogShown = true; return StaticDialog; end
		function StaticDialog_Hide() dialogShown = false; record("hide dialog"); end

		function BankFrame_IsBankSlot(slot) return slot >= 100; end
		function BankFrame_FindFreeBankSlot() return 101; end
		function BankFrame_FindFreeInventorySlot() return freeSlot; end
		function UIErrorFrame_AddMessage(text) record("error " .. text); end
		function Localize(key) return key; end

		cursorHasItem = false;
		function CursorHasItem() return cursorHasItem; end
		function ClearCursorItem() record("clear cursor"); end
		function MailFrame_ClearAttachment() record("clear mail"); end

		function SplitContainerItem(slot, count, destination) record("split " .. slot .. " " .. count .. " " .. destination); end
		function SortInventory() record("sort"); end
	)lua";

	std::string RunInventory(const std::string& chunk)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		const std::string script = std::string(MMO_UI_SCRIPT_DIR) + "/InventoryFrame.lua";
		const bool ok = luaL_dostring(state, g_inventoryStubs) == LUA_OK &&
			luaL_dofile(state, script.c_str()) == LUA_OK &&
			luaL_dostring(state, chunk.c_str()) == LUA_OK;
		if (!ok)
		{
			FAIL(lua_tostring(state, -1));
		}

		lua_getglobal(state, "calls");
		const std::string calls = lua_tostring(state, -1);
		lua_close(state);
		return calls;
	}
}

TEST_CASE("Split dialog moves the entered amount into a free slot", "[inventory_frame]")
{
	CHECK(RunInventory("SplitItemStack_Show(23); SplitItemStack_Accept('3');") == "edit 2;split 23 3 30;");

	// A stack in the bank stays in the bank.
	CHECK(RunInventory("SplitItemStack_Show(100); SplitItemStack_Accept('3');") == "edit 2;split 100 3 101;");

	// Single items have nothing to split.
	CHECK(RunInventory("item.count = 1; SplitItemStack_Show(23);") == "");
}

TEST_CASE("Split dialog refuses amounts that are not possible", "[inventory_frame]")
{
	for (const char* amount : { "0", "-1", "5", "261", "1.5", "abc", "" })
	{
		CAPTURE(amount);
		CHECK(RunInventory(std::string("SplitItemStack_Show(23); SplitItemStack_Accept('") + amount + "');") == "edit 2;error SPLIT_ITEM_INVALID;");
	}

	CHECK(RunInventory("SplitItemStack_Show(23); freeSlot = nil; SplitItemStack_Accept('3');") == "edit 2;error SPLIT_ITEM_NO_SPACE;");
}

TEST_CASE("Split dialog does nothing once the slot holds another item", "[inventory_frame]")
{
	CHECK(RunInventory("SplitItemStack_Show(23); item.id = 8; SplitItemStack_Accept('3');") == "edit 2;");
	CHECK(RunInventory("SplitItemStack_Show(23); item = nil; SplitItemStack_Accept('3');") == "edit 2;");
}

TEST_CASE("Sorting lets go of the held item, the mail attachment and open item dialogs", "[inventory_frame]")
{
	CHECK(RunInventory("cursorHasItem = true; StaticDialog_Show('DESTROY_ITEM'); InventoryFrame_Sort();") ==
		"hide dialog;clear cursor;clear mail;sort;");

	// Unrelated dialogs stay open.
	CHECK(RunInventory("StaticDialog_Show('PARTY_INVITE'); InventoryFrame_Sort();") == "clear mail;sort;");
}

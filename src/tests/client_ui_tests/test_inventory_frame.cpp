// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// The inventory window: its rows, scrolling and the buttons that buy bag slots. Also the sort button and the
// split dialog: what they ask the client to do, and that they let go of everything that remembers an item by its slot.

#include "catch.hpp"

#include <string>

#include "lua/lua.hpp"

namespace
{
	const char* g_inventoryStubs = R"lua(
		calls = "";
		local function record(text) calls = calls .. text .. ";"; end

		item = { id = 7, count = 5 };
		itemSlots = { [23] = true, [100] = true };
		full = false;
		dialogShown = false;

		function GetInventorySlotItem(unit, slot)
			return item and (full or itemSlots[slot]) and {
				GetId = function(self) return item.id; end,
				GetName = function(self) return "Cloth"; end,
				GetStackCount = function(self) return item.count; end,
			} or nil;
		end

		-- Backpack 23 to 38. The bag slots have the numbers of the client, the size of a bag is in bagSizes.
		BAG_SLOT_CHARACTER, BAG_SLOT_REALM = 0, 1;
		numBagSlots, numRealmBagSlots = 4, 0;
		bagSizes = {};
		prices = { [BAG_SLOT_CHARACTER] = 5000, [BAG_SLOT_REALM] = 100000 };
		money = 5000;
		function GetBackpackSlot(index) return 23 + index; end
		function GetNumBagSlots() return numBagSlots; end
		function GetNumRealmBagSlots() return numRealmBagSlots; end
		function GetBagSlotId(index)
			if index > 7 then return -1; end
			return 255 * 256 + (index < 4 and 19 + index or 83 + index);
		end
		function GetRealmBagSlotId(index) return index < 4 and 255 * 256 + 91 + index or -1; end
		function GetSlotContainerSize(slot) return bagSizes[slot] or 0; end
		function GetNextBagSlotPrice(kind) return prices[kind]; end
		function BuyBagSlot(kind) record("buy " .. kind); end
		function UnitMoney() return money; end

		StaticDialog = {
			which = nil,
			editBox = { SetText = function(self, text) record("edit " .. text); end },
			IsVisible = function(self) return dialogShown; end,
		};
		function StaticDialog_Show(which) StaticDialog.which = which; dialogShown = true; return StaticDialog; end
		function StaticDialog_Hide() dialogShown = false; record("hide dialog"); end

		function BankFrame_IsBankSlot(slot) return slot >= 100 and slot < 200; end
		function BankFrame_FindFreeBankSlot() return 101; end
		function UIErrorFrame_AddMessage(text) record("error " .. text); end
		function Localize(key) return key; end

		cursorHasItem = false;
		function CursorHasItem() return cursorHasItem; end
		function ClearCursorItem() record("clear cursor"); end
		function MailFrame_ClearAttachment() record("clear mail"); end

		function SplitContainerItem(slot, count, destination) record("split " .. slot .. " " .. count .. " " .. destination); end
		function SortInventory() record("sort"); end
	)lua";

	/// As much of the frame library as the window needs, so that a test can look at what is shown.
	const char* g_frameStubs = R"lua(
		AnchorPoint = setmetatable({}, { __index = function(_, name) return name; end });
		function GetUIScale() return { x = 1, y = 1 }; end
		function GetCursorPosition() return { x = 0, y = 0 }; end

		local methods = {
			Show = function(self) self.visible = true; end,
			Hide = function(self) self.visible = false; end,
			IsVisible = function(self) return self.visible; end,
			Enable = function(self) self.enabled = true; end,
			Disable = function(self) self.enabled = false; end,
			IsEnabled = function(self) return self.enabled; end,
			SetWidth = function(self, width) self.width = width; end,
			SetHeight = function(self, height) self.height = height; end,
			SetSize = function(self, width, height) self.width, self.height = width, height; end,
			GetWidth = function(self) return self.width; end,
			GetHeight = function(self) return self.height; end,
			SetAnchor = function(self, point, _, _, offset) self.anchors[point] = offset; end,
			ClearAnchors = function(self) self.anchors = {}; end,
			GetParent = function(self) return self.parent; end,
			GetRect = function(self) return { left = 0, top = 0, right = self.width, bottom = self.height }; end,
			AddChild = function(self, child) child.parent = self; table.insert(self.children, child); end,
			GetChild = function(self, index) return self.children[index + 1]; end,
			RegisterEvent = function(self, name, handler) self.events[name] = handler; end,
			SetClickedHandler = function(self, handler) self.clicked = handler; end,
			SetOnMouseWheelHandler = function(self, handler) self.wheel = handler; end,
			SetOnValueChangedHandler = function(self, handler) self.changed = handler; end,
			GetProperty = function(self, name) return self.properties[name]; end,
			SetProperty = function(self, name, value) self.properties[name] = value; end,
			IsHovered = function(self) return self == hovered; end,
			-- The scroll bar keeps its value inside its range, and reports a change.
			SetMaximum = function(self, maximum)
				self.maximum = maximum;
				if self.value > maximum then self:SetValue(maximum); end
			end,
			GetMaximum = function(self) return self.maximum; end,
			GetValue = function(self) return self.value; end,
			SetValue = function(self, value)
				value = math.max(0, math.min(value, self.maximum));
				if value ~= self.value then
					self.value = value;
					if self.changed then self.changed(self, value); end
				end
			end,
		};
		local function Nothing() end
		local meta = { __index = function(_, name) return methods[name] or (name:match("^%u") and Nothing) or nil; end };
		function NewFrame(width, height)
			local frame = setmetatable({
				width = width or 100, height = height or 50, visible = true, enabled = true, value = 0, maximum = 0,
				children = {}, anchors = {}, events = {}, properties = {},
			}, meta);
			frame.Clone = function() return NewFrame(frame.width, frame.height); end
			return frame;
		end

		GameParent = NewFrame(3840, 2160);
		for _, name in ipairs({ "InventoryFrame", "InventoryTitleBar", "PlayerMoney", "ItemSlotContainer", "InventoryScrollBar",
			"InventoryBagsTitle", "InventoryRealmBagsTitle", "InventoryRealmBagsHint", "InventoryBuyBagSlotButton",
			"InventoryBuyRealmBagSlotButton", "GameTooltip", "PlayerMoneyFrame_GoldButton", "PlayerMoneyFrame_SilverButton",
			"PlayerMoneyFrame_CopperButton" }) do
			_G[name] = NewFrame();
			_G[name].GetName = function() return name; end;
		end
		InventoryItemButtonTemplate = NewFrame(128, 128);
		InventoryFrame.parent = GameParent;
		InventoryTitleBar:AddChild(NewFrame());
		InventoryFrame:AddChild(InventoryTitleBar);
		function InventoryItemButton_EnableQualityBorder() end
		-- Like the real one: an empty slot leaves the tooltip as it is.
		function InventoryItemButton_OnEnter(button)
			if GetInventorySlotItem("player", button.id) then
				GameTooltip.slot = button.id;
				GameTooltip.count = item.count;
				GameTooltip:Show();
			end
		end
		function AddMenuBarButton() end
		function RefreshMoneyFrame() end

		-- Bags of ten slots in all bag slots of the character, 16 + 80 slots without realm bags.
		function UnlockAll()
			numBagSlots, numRealmBagSlots = 8, 4;
			prices = { [BAG_SLOT_CHARACTER] = 0, [BAG_SLOT_REALM] = 0 };
		end
		function FillBags(size, realmSize)
			for index = 0, numBagSlots - 1 do bagSizes[GetBagSlotId(index)] = size; end
			for index = 0, numRealmBagSlots - 1 do bagSizes[GetRealmBagSlotId(index)] = realmSize; end
		end
		function Fire(event) InventoryFrame.events[event](InventoryFrame); end

		-- The rows as text: h = heading, b = bags, i = items, t = the text about realm bags.
		function RowKinds()
			local letters = { header = "h", bags = "b", items = "i", hint = "t" };
			local text = "";
			for _, row in ipairs(InventoryFrame_BuildRows()) do text = text .. letters[row.kind]; end
			return text;
		end

		-- The shown buttons whose upper edge lies in the visible part, by the slot they stand for.
		function ShownSlots()
			local slots, bagSlots, rows = {}, {}, {};
			for _, child in ipairs(ItemSlotContainer.children) do
				if child.visible then
					assert(child.id and child.id >= 0, "a shown button without a slot");
					assert(not slots[child.id], "two buttons for slot " .. child.id);
					slots[child.id] = child;
					if math.floor(child.id / 256) == 255 then bagSlots[child.id] = child;
					else rows[child.anchors.TOP] = true; end
				end
			end
			return slots, bagSlots, rows;
		end
		function Count(values)
			local count = 0;
			for _ in pairs(values) do count = count + 1; end
			return count;
		end
		-- Every shown button has to stand for a slot that exists.
		function CheckShownSlotsExist()
			local known = {};
			for _, row in ipairs(InventoryFrame_BuildRows()) do
				for _, slot in ipairs(row.slots) do known[slot] = true; end
			end
			for slot in pairs(ShownSlots()) do assert(known[slot], "slot " .. slot .. " is not in the list"); end
		end
	)lua";

	std::string RunInventory(const std::string& chunk)
	{
		lua_State* state = luaL_newstate();
		REQUIRE(state != nullptr);
		luaL_openlibs(state);

		const std::string script = std::string(MMO_UI_SCRIPT_DIR) + "/InventoryFrame.lua";
		const bool ok = luaL_dostring(state, g_inventoryStubs) == LUA_OK &&
			luaL_dostring(state, g_frameStubs) == LUA_OK &&
			luaL_dostring(state, "function LoadScript(name) dofile('" MMO_UI_SCRIPT_DIR "/' .. name); end") == LUA_OK &&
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

	/// Runs a chunk against the loaded window; the chunk checks with assert.
	void CheckWindow(const std::string& chunk)
	{
		RunInventory("InventoryFrame_Load(InventoryFrame);" + chunk);
	}
}

TEST_CASE("Split dialog moves the entered amount into a free slot", "[inventory_frame]")
{
	CHECK(RunInventory("SplitItemStack_Show(23); SplitItemStack_Accept('3');") == "edit 2;split 23 3 24;");

	// A stack in the bank stays in the bank.
	CHECK(RunInventory("SplitItemStack_Show(100); SplitItemStack_Accept('3');") == "edit 2;split 100 3 101;");

	// A stack in a realm bag stays in the realm bags while they have room.
	const std::string realmBag = "numRealmBagSlots = 1; bagSizes[GetRealmBagSlotId(0)] = 2; itemSlots[91 * 256] = true;";
	CHECK(RunInventory(realmBag + "SplitItemStack_Show(91 * 256); SplitItemStack_Accept('3');") == "edit 2;split 23296 3 23297;");
	CHECK(RunInventory(realmBag + "itemSlots[91 * 256 + 1] = true; SplitItemStack_Show(91 * 256); SplitItemStack_Accept('3');") ==
		"edit 2;split 23296 3 24;");

	// A stack of the character never goes into a realm bag.
	CHECK(RunInventory(realmBag + "for slot = 23, 38 do itemSlots[slot] = true; end SplitItemStack_Show(23); SplitItemStack_Accept('3');") ==
		"edit 2;error SPLIT_ITEM_NO_SPACE;");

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

	CHECK(RunInventory("SplitItemStack_Show(23); full = true; SplitItemStack_Accept('3');") == "edit 2;error SPLIT_ITEM_NO_SPACE;");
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

TEST_CASE("Inventory rows show the character's bags first, then the realm bags", "[inventory_frame]")
{
	CheckWindow(R"lua(
		assert(RowKinds() == "hbiiht", RowKinds());
		local rows = InventoryFrame_BuildRows();
		assert(rows[1].section == BAG_SLOT_CHARACTER and rows[5].section == BAG_SLOT_REALM);
		assert(#rows[2].slots == 4 and rows[2].slots[4] == GetBagSlotId(3));
		assert(#rows[3].slots == 8 and rows[3].slots[1] == GetBackpackSlot(0));

		-- Additional bags count to the character, a section starts a new row of items.
		numBagSlots, numRealmBagSlots = 5, 2;
		bagSizes = { [GetBagSlotId(4)] = 2, [GetRealmBagSlotId(1)] = 9 };
		assert(RowKinds() == "hbiiihbii", RowKinds());
		rows = InventoryFrame_BuildRows();
		assert(#rows[5].slots == 2 and rows[5].slots[2] == 87 * 256 + 1);
		assert(#rows[8].slots == 8 and rows[8].slots[1] == 92 * 256 and #rows[9].slots == 1);

		-- A bag in a slot that is not unlocked is not reachable.
		numRealmBagSlots = 1;
		assert(RowKinds() == "hbiiihb", RowKinds());
	)lua");
}

TEST_CASE("The button that buys a bag slot stands behind the last one", "[inventory_frame]")
{
	CheckWindow(R"lua(
		local size = InventoryItemButtonTemplate:GetWidth() * 0.8;
		local function Column(button) return math.floor(button.anchors.LEFT / size + 0.5); end

		assert(InventoryBuyBagSlotButton.visible and Column(InventoryBuyBagSlotButton) == 4);
		assert(InventoryBuyRealmBagSlotButton.visible and Column(InventoryBuyRealmBagSlotButton) == 0);
		assert(InventoryRealmBagsHint.visible);

		numBagSlots, numRealmBagSlots = 7, 2;
		Fire("BAG_SLOTS_CHANGED");
		local _, bagSlots = ShownSlots();
		assert(Count(bagSlots) == 9);
		assert(Column(InventoryBuyBagSlotButton) == 7 and Column(InventoryBuyRealmBagSlotButton) == 2);
		assert(InventoryBuyBagSlotButton.anchors.TOP == bagSlots[GetBagSlotId(6)].anchors.TOP);
		assert(not InventoryRealmBagsHint.visible);

		UnlockAll();
		Fire("BAG_SLOTS_CHANGED");
		assert(not InventoryBuyBagSlotButton.visible and not InventoryBuyRealmBagSlotButton.visible);
	)lua");
}

TEST_CASE("A bag slot can only be bought with enough money", "[inventory_frame]")
{
	CheckWindow(R"lua(
		assert(InventoryBuyBagSlotButton.enabled and not InventoryBuyRealmBagSlotButton.enabled);
		money = 4999;
		Fire("MONEY_CHANGED");
		assert(not InventoryBuyBagSlotButton.enabled);
		money = 100000;
		Fire("MONEY_CHANGED");
		assert(InventoryBuyBagSlotButton.enabled and InventoryBuyRealmBagSlotButton.enabled);
	)lua");
}

TEST_CASE("Buying a bag slot asks first and never charges another price than the one shown", "[inventory_frame]")
{
	const std::string ask = "InventoryFrame_BuyBagSlot(BAG_SLOT_REALM); assert(StaticDialog.which == 'BUY_REALM_BAG_SLOT');";
	CHECK(RunInventory(ask) == "");
	CHECK(RunInventory(ask + "dialogShown = false; InventoryFrame_ConfirmBuyBagSlot();") == "buy 1;");

	// The slot before was confirmed while the question was open: ask again with the new price.
	CHECK(RunInventory(ask + "dialogShown = false; prices[BAG_SLOT_REALM] = 500000; InventoryFrame_ConfirmBuyBagSlot(); assert(dialogShown);") == "");
	CHECK(RunInventory(ask + "dialogShown = false; prices[BAG_SLOT_REALM] = 0; InventoryFrame_ConfirmBuyBagSlot(); assert(not dialogShown);") == "");
}

TEST_CASE("The inventory window scrolls when there are more rows than it shows", "[inventory_frame]")
{
	CheckWindow(R"lua(
		assert(not InventoryScrollBar.visible and InventoryScrollBar.maximum == 0);
		InventoryFrame.wheel(InventoryFrame, -1);
		CheckShownSlotsExist();

		UnlockAll();
		FillBags(23, 0);
		Fire("EQUIPMENT_CHANGED");
		local _, _, itemRows = ShownSlots();
		assert(Count(itemRows) == INVENTORY_MAX_ITEM_ROWS, Count(itemRows));
		assert(InventoryScrollBar.visible);

		-- At the end the last row is visible in full, and one step less would cut it off.
		local rows = InventoryFrame_BuildRows();
		local maximum = InventoryScrollBar.maximum;
		assert(#rows == 29 and maximum > 0 and maximum < #rows);
		InventoryFrame_SetScroll(1000);
		assert(InventoryScrollBar.value == maximum);
		local _, bagSlots = ShownSlots();
		local size = InventoryItemButtonTemplate:GetWidth() * 0.8;
		local last = bagSlots[GetRealmBagSlotId(3)];
		assert(last and last.anchors.TOP + size <= ItemSlotContainer.height + 0.01);
		CheckShownSlotsExist();

		InventoryFrame_SetScroll(maximum - 1);
		_, bagSlots = ShownSlots();
		last = bagSlots[GetRealmBagSlotId(3)];
		assert(not last or last.anchors.TOP + size > ItemSlotContainer.height);

		-- The wheel moves by one row, up with a positive delta.
		InventoryFrame.wheel(InventoryFrame, 1);
		assert(InventoryScrollBar.value == maximum - 2);
	)lua");
}

TEST_CASE("The inventory window is never higher than the screen", "[inventory_frame]")
{
	CheckWindow(R"lua(
		UnlockAll();
		FillBags(23, 23);
		GameParent.height = 1000;
		Fire("EQUIPMENT_CHANGED");
		assert(InventoryFrame.height <= 1000 - 128, InventoryFrame.height);
		InventoryFrame_SetScroll(1000);
		CheckShownSlotsExist();
	)lua");
}

TEST_CASE("The inventory keeps its scroll position when items change", "[inventory_frame]")
{
	CheckWindow(R"lua(
		UnlockAll();
		FillBags(23, 8);
		Fire("EQUIPMENT_CHANGED");
		InventoryFrame_SetScroll(5);
		Fire("EQUIPMENT_CHANGED");
		Fire("MONEY_CHANGED");
		assert(InventoryScrollBar.value == 5);
		assert(ShownSlots()[InventoryFrame_BuildRows()[6].slots[1]].anchors.TOP == 0);

		-- With fewer bags it moves up as far as needed.
		InventoryFrame_SetScroll(1000);
		FillBags(9, 0);
		Fire("EQUIPMENT_CHANGED");
		assert(InventoryScrollBar.value == InventoryScrollBar.maximum and InventoryScrollBar.maximum > 0);
		CheckShownSlotsExist();

		FillBags(0, 0);
		Fire("EQUIPMENT_CHANGED");
		assert(InventoryScrollBar.value == 0 and not InventoryScrollBar.visible);
		CheckShownSlotsExist();
	)lua");
}

TEST_CASE("The tooltip follows the inventory button under the mouse", "[inventory_frame]")
{
	CheckWindow(R"lua(
		full = true;
		GameTooltip:Hide();
		local function Hover(button)
			hovered = button;
			InventoryItemButton_OnEnter(button);
		end

		-- Another item in the same slot, with and without a change of the equipment.
		Hover(ShownSlots()[23]);
		for index, event in ipairs({ "EQUIPMENT_CHANGED", "INVENTORY_CHANGED", "ITEM_COUNT_CHANGED" }) do
			item.count = 10 + index;
			Fire(event);
			assert(GameTooltip.visible and GameTooltip.count == 10 + index, event);
		end

		-- The item is gone.
		full, itemSlots = false, {};
		Fire("INVENTORY_CHANGED");
		assert(not GameTooltip.visible);

		-- The button under the mouse stands for another slot after scrolling and after a change of the bags.
		full = true;
		UnlockAll();
		FillBags(23, 8);
		Fire("EQUIPMENT_CHANGED");
		InventoryFrame_SetScroll(4);
		Hover(ShownSlots()[InventoryFrame_BuildRows()[6].slots[1]]);
		local before = hovered.id;
		InventoryFrame_SetScroll(5);
		assert(hovered.id ~= before and GameTooltip.visible and GameTooltip.slot == hovered.id);
		before = hovered.id;
		bagSizes[GetBagSlotId(0)] = 0;
		Fire("EQUIPMENT_CHANGED");
		assert(hovered.id ~= before and GameTooltip.slot == hovered.id);

		-- Bag slots have tooltips as well.
		InventoryFrame_SetScroll(0);
		Hover(ShownSlots()[GetBagSlotId(1)]);
		item.count = 1;
		Fire("EQUIPMENT_CHANGED");
		assert(GameTooltip.visible and GameTooltip.slot == GetBagSlotId(1) and GameTooltip.count == 1);

		-- A button that is no longer shown has no tooltip.
		InventoryFrame_SetScroll(1000);
		if hovered.visible then assert(GameTooltip.slot == hovered.id); else assert(not GameTooltip.visible); end
	)lua");
}

TEST_CASE("The inventory leaves the tooltips of other windows alone", "[inventory_frame]")
{
	CheckWindow(R"lua(
		full = true;
		GameTooltip.slot = "other";
		GameTooltip:Show();
		for _, event in ipairs({ "EQUIPMENT_CHANGED", "BAG_SLOTS_CHANGED", "INVENTORY_CHANGED", "ITEM_COUNT_CHANGED" }) do
			Fire(event);
		end
		assert(GameTooltip.visible and GameTooltip.slot == "other");
	)lua");
}

TEST_CASE("The question before a purchase names the kind of bag slot, also when the other button is clicked", "[inventory_frame]")
{
	CheckWindow(R"lua(
		-- The real dialog, with the texts as their keys.
		for _, name in ipairs({ "StaticDialog", "StaticDialogLabel", "StaticDialogEditBox", "StaticDialogMoneyFrame",
			"StaticDialogButton1", "StaticDialogButton2", "StaticDialogButton3" }) do
			local frame = NewFrame();
			frame.GetName = function() return name; end;
			frame.SetText = function(self, text) self.text = text; end;
			frame.GetTextWidth = function() return 100; end;
			frame.GetTextHeight = function() return 20; end;
			_G[name] = frame;
		end
		function GetUnit() return { IsAlive = function() return true; end }; end
		local shownPrice;
		function RefreshMoneyFrame(name, money) if name == "StaticDialogMoneyFrame" then shownPrice = money; end end
		LoadScript("StaticDialog.lua");

		InventoryBuyBagSlot_OnClick(InventoryBuyRealmBagSlotButton);
		assert(StaticDialogLabel.text == "BUY_REALM_BAG_SLOT_CONFIRM", StaticDialogLabel.text);
		assert(StaticDialog.visible and shownPrice == 100000);

		InventoryBuyBagSlot_OnClick(InventoryBuyBagSlotButton);
		assert(StaticDialogLabel.text == "BUY_BAG_SLOT_CONFIRM", StaticDialogLabel.text);
		assert(StaticDialog.visible and shownPrice == 5000);

		StaticDialog_Button1Clicked();
		assert(calls == "buy 0;" and not StaticDialog.visible, calls);

		-- The question that comes back with a new price is of the same kind.
		InventoryBuyBagSlot_OnClick(InventoryBuyRealmBagSlotButton);
		prices[BAG_SLOT_REALM] = 500000;
		StaticDialog_Button1Clicked();
		assert(calls == "buy 0;" and StaticDialog.visible and shownPrice == 500000);
		assert(StaticDialogLabel.text == "BUY_REALM_BAG_SLOT_CONFIRM");
	)lua");
}

TEST_CASE("The price of a bag slot leaves out empty units, other sums in the tooltip do not", "[inventory_frame]")
{
	CheckWindow(R"lua(
		for _, unit in ipairs({ "Gold", "Silver", "Copper" }) do
			_G["TooltipMoneyFrame_" .. unit .. "Coin"] = NewFrame();
			local button = NewFrame();
			button.GetTextWidth = function() return 20; end;
			_G["TooltipMoneyFrame_" .. unit .. "Button"] = button;
		end
		GameTooltipLines, TooltipMoneyFrame, TooltipMoneyText = NewFrame(), NewFrame(), NewFrame();
		GameTooltip.parent = GameParent;
		LoadScript("MoneyFrame.lua");
		LoadScript("GameTooltip.lua");
		function GameTooltip_AddLine() end

		local function Units()
			local text = "";
			for _, unit in ipairs({ "Gold", "Silver", "Copper" }) do
				local button, coin = _G["TooltipMoneyFrame_" .. unit .. "Button"], _G["TooltipMoneyFrame_" .. unit .. "Coin"];
				assert(button.visible == coin.visible);
				if button.visible then text = text .. unit:sub(1, 1); end
			end
			return text;
		end
		local function Price(price)
			prices[BAG_SLOT_REALM] = price;
			InventoryBuyBagSlot_OnEnter(InventoryBuyRealmBagSlotButton);
			return Units();
		end

		assert(Price(100000) == "G", Units());
		assert(Price(5000) == "S", Units());
		assert(Price(12500) == "GS", Units());

		-- What a vendor pays.
		GameTooltip_SetMoney(100000);
		assert(Units() == "GSC", Units());
	)lua");
}

TEST_CASE("A right click on an item in the bank never puts it into a realm bag", "[inventory_frame]")
{
	CheckWindow(R"lua(
		LoadScript("BankFrame.lua");
		function PickupContainerItem(slot) calls = calls .. slot .. ";"; end
		numRealmBagSlots = 1;
		bagSizes[GetRealmBagSlotId(0)] = 8;
		local bankSlot = BANK_FIRST_ITEM_SLOT;

		-- To the last free slot of the character, and nowhere once there is none.
		for slot = 23, 37 do itemSlots[slot] = true; end
		BankFrame_OnItemRightClicked(bankSlot);
		assert(calls == bankSlot .. ";38;", calls);
		itemSlots[38] = true;
		BankFrame_OnItemRightClicked(bankSlot);
		assert(calls == bankSlot .. ";38;", calls);
	)lua");
}

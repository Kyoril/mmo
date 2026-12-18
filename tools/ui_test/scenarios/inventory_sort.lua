-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Inventory with the sort button and the split dialog opened on a stack.
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")
InventoryFrame:Show()

local previousItem = GetInventorySlotItem
function GetInventorySlotItem(unit, slot)
	local item = previousItem(unit, slot)
	if item and not item.GetId then
		function item:GetId() return 1 end
	end
	return item
end

SplitItemStack_Show(GetBackpackSlot(2))

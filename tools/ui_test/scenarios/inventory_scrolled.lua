-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- All bag slots bought and filled: more rows than the window shows, scrolled to the middle.
dofile(UiTest.scenarioDir .. "inventory_fixture.lua")
UiTest.ShowInventory({
	bagSlots = 8, bags = { [0] = 8, 8, 8, 8, 8, 8, 8, 6 }, realmBagSlots = 3, realmBags = { [0] = 8, 8, 6 },
	fill = 0.85, money = 7284735,
})
InventoryFrame_SetScroll(3)

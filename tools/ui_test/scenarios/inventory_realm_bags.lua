-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Some bought bag slots and two realm bags; everything fits without scrolling.
dofile(UiTest.scenarioDir .. "inventory_fixture.lua")
UiTest.ShowInventory({
	bagSlots = 6, bags = { [0] = 8, 8, 6, 6 }, realmBagSlots = 2, realmBags = { [0] = 8, 6 }, money = 1284735,
})

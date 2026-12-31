-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The plus buttons without enough gold. For the tooltip send "hover 1520 940" at 1920x1080.
dofile(UiTest.scenarioDir .. "inventory_fixture.lua")
UiTest.ShowInventory({ bagSlots = 4, bags = { [0] = 6 }, realmBagSlots = 0, fill = 0.4, money = 4735 })

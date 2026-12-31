-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- A new character: four bag slots, one bag, and no realm bag slot yet, so the section explains itself.
dofile(UiTest.scenarioDir .. "inventory_fixture.lua")
UiTest.ShowInventory({ bagSlots = 4, bags = { [0] = 6 }, realmBagSlots = 0, fill = 0.4, money = 184735 })

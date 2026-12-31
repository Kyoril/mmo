-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The option that puts loot into realm bags, on the interface page of the options.
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")
UiTest.data.numRealmBagSlots = 2
ShowUIPanel(OptionsFrame)
OptionsFrame_SelectCategory(3)

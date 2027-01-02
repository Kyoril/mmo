-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The settings of the performance display, on the interface page of the options.
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")
SetCVar("PerformanceDisplay", "1")
PerformanceDisplay_UpdateSettings()
ShowUIPanel(OptionsFrame)
OptionsFrame_SelectCategory(3)
OptionsContentScrollBar:SetValue(900)

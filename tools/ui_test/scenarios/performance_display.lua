-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The performance display in the lower right corner, with its tooltip.
-- Try other states with: lua UiTest.data.network.node = 180
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")
SetCVar("PerformanceDisplay", "1")
PerformanceDisplay_UpdateSettings()
PerformanceDisplay_OnEnter(PerformanceDisplayFrame)

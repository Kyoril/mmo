-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- A hint about a whole window: the first visit to a vendor.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
UiTest.data.tutorial.done = { [1] = true }
UiTest.data.tutorial.introRewarded = true
TutorialScenario_Enter()
ShowUIPanel(VendorFrame)

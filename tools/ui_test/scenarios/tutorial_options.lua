-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The tutorial's entries on the interface page of the options.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
TutorialScenario_Enter()
ShowUIPanel(OptionsFrame)
OptionsFrame_SelectCategory(3)

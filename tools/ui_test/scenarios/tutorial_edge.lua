-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- A contextual hint at a button in the corner of the screen: the panel has to stay on screen.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
UiTest.data.units.player.level = 5
UiTest.data.units.player.availableAttributePoints = 3
UiTest.data.tutorial.done = { [1] = true }
UiTest.data.tutorial.introRewarded = true
TutorialScenario_Enter()

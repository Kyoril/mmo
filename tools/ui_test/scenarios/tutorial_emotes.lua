-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The hint of the emote window: emotes fit on the action bar like spells.
dofile(UiTest.scenarioDir .. "emotes.lua")
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
UiTest.data.tutorial.done = { [1] = true }
UiTest.data.tutorial.introRewarded = true
TutorialScenario_Enter()

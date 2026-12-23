-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The fighting step in the quest area, during the fight: text of the active class at the action bar.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
UiTest.data.tutorial.inQuestArea = true
UiTest.data.tutorial.combat = true
UiTest.data.units.target = UiTest.MakeUnit({ name = "Boar", level = 1, health = 30, maxHealth = 42, alive = true, hostile = true, friendly = false })
UiTest.FireEvent("PLAYER_TARGET_CHANGED")
TutorialScenario_AddQuest(0)
TutorialScenario_Enter()

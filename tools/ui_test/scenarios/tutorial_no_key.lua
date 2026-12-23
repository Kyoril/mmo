-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Like tutorial_target for a player without a key for the map: the hint does not mention one.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
function GetKeysForBinding() return {} end
TutorialScenario_AddQuest(0)
TutorialScenario_Enter()

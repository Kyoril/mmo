-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- A hint at the left edge of the screen: the first group.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
UiTest.data.tutorial.done = { [1] = true }
UiTest.data.tutorial.introRewarded = true
UiTest.data.units.party1 = UiTest.MakeUnit({ name = "Taren", level = 6, health = 90, maxHealth = 140, alive = true })
function GetPartySize() return 1 end
function HasPartyMember(index) return index == 1 end
UiTest.FireEvent("PARTY_MEMBERS_CHANGED")
TutorialScenario_Enter()

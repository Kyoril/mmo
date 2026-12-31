-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The hint about realm bags beside the open inventory: it covers neither the bag rows nor the plus buttons.
-- The bag hint (34) was read before, every other hint is done as well.
dofile(UiTest.scenarioDir .. "tutorial_fixture.lua")
dofile(UiTest.scenarioDir .. "inventory_fixture.lua")

UiTest.data.tutorial.introRewarded = true
for id = 1, 44 do
	UiTest.data.tutorial.done[id] = id ~= 35
end

UiTest.ShowInventory({
	bagSlots = 6, bags = { [0] = 8, 8, 6, 6 }, realmBagSlots = 2, realmBags = { [0] = 8, 6 }, money = 1284735,
})
TutorialScenario_Enter()

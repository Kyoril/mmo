-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The notice is collapsed to the time that is left.
dofile(UiTest.scenarioDir .. "world.lua")

UiTest.data.worldMerge.seconds = 583
UiTest.FireEvent("WORLD_MERGE_CHANGED")
WorldMerge_Toggle()

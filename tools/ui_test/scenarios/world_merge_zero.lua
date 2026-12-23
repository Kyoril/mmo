-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The time is up.
dofile(UiTest.scenarioDir .. "world.lua")

UiTest.data.worldMerge.seconds = 0
UiTest.FireEvent("WORLD_MERGE_CHANGED")

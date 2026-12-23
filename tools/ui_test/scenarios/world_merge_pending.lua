-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The player wants to switch but is not free yet.
dofile(UiTest.scenarioDir .. "world.lua")

UiTest.data.worldMerge.seconds = 583
UiTest.FireEvent("WORLD_MERGE_CHANGED")
SwitchWorldNow()

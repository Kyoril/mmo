-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- This world will be merged with another one in about ten minutes.
dofile(UiTest.scenarioDir .. "world.lua")

UiTest.data.worldMerge.seconds = 583
UiTest.FireEvent("WORLD_MERGE_CHANGED")

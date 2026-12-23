-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- A group member switches already.
dofile(UiTest.scenarioDir .. "world.lua")

UiTest.data.worldMerge.seconds = 583
UiTest.FireEvent("WORLD_MERGE_CHANGED")
UiTest.FireEvent("WORLD_MERGE_GROUP_SWITCH", "Annabelle")

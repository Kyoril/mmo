-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Breath bar in the upper middle of the screen: the character has been diving for a while.
-- Try other states with: lua UiTest.data.breath.current = 4 / event PLAYER_BREATH_CHANGED
dofile(UiTest.scenarioDir .. "world.lua")

UiTest.data.breath = { current = 19, max = 30 }
UiTest.FireEvent("PLAYER_BREATH_CHANGED")

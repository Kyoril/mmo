-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The character has come to another shard while windows were open: they stay open and refresh.
dofile(UiTest.scenarioDir .. "world.lua")

ShowUIPanel(CharacterWindow)
ShowUIPanel(TalentFrame)
UiTest.FireEvent("PLAYER_CHANGED_SHARD")

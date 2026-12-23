-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The login queue dialog over the character screen (run with --glue).
dofile(UiTest.scenarioDir .. "glue.lua")
CharList_Show()
UiTest.FireEvent("LOGIN_QUEUE_STATUS", 127)
-- An update changes the text only.
UiTest.FireEvent("LOGIN_QUEUE_STATUS", 42)

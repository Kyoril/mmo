-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The feedback window without a subject, switched to "problem".
dofile(UiTest.scenarioDir .. "world.lua")
BugReporter_Open(nil)
BugReportFrame_SelectKind("problem")

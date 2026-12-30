-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The feedback window about an item, as it opens: on "idea or wish". Checks the switch on the way:
-- what was typed stays, an entry being sent keeps its kind, and every opening starts on "wish".
dofile(UiTest.scenarioDir .. "world.lua")

local sent = {}
function SubmitBugReport(kind, subjectType, subjectId, subjectGuid, subjectName, comment)
	sent = { kind = kind, type = subjectType, id = subjectId, comment = comment }
	return true
end

local function check(condition, message)
	if not condition then
		error("feedback window: " .. message)
	end
end

local item = { type = "item", id = 1, guid = "0", name = "Chunk of Boar Meat", icon = nil }
BugReporter_Open(item)
local wishPrompt = BugReportPrompt:GetText()
check(BugReportWishButton:IsChecked() and not BugReportProblemButton:IsChecked(), "does not open on wish")

BugReportCommentField:SetText("A recipe that uses this meat.")
BugReportFrame_SelectKind("problem")
check(BugReportProblemButton:IsChecked() and not BugReportWishButton:IsChecked(), "the switch did not move")
check(BugReportPrompt:GetText() ~= wishPrompt, "the question did not change")
check(BugReportCommentField:GetText() == "A recipe that uses this meat.", "the typed text was lost")

BugReportFrame_Submit()
check(sent.kind == "problem" and sent.type == "item" and sent.id == 1, "sent the wrong kind or subject")
BugReportFrame_SelectKind("wish")
check(BugReporter.kind == "problem" and BugReportProblemButton:IsChecked(), "the kind changed while sending")
UiTest.FireEvent("BUG_REPORT_RESULT", "ACCEPTED")
check(not BugReportFrame:IsVisible(), "stays open after it was accepted")

BugReporter_Open(item)
check(BugReporter.kind == "wish" and BugReportPrompt:GetText() == wishPrompt, "does not reopen on wish")
BugReportCommentField:SetText("A recipe that uses this meat.")

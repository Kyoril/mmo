-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- Tutorial (TutorialClient). Switched off by default so that no other scenario gets a hint on top; the
-- tutorial_* scenarios change UiTest.data.tutorial before they enter the world. Changes are applied
-- here like in the client and printed, so clicks show up in ui_test.log.

UiTest.data.tutorial = {
	known = true, enabled = false, introRewarded = false, done = {},
	x = 0, y = 0, z = 0, inQuestArea = false, kills = 0, class = 1,
	combat = false, sitting = false, gliding = false, instance = false, spells = {},
}

local function Tutorial()
	return UiTest.data.tutorial
end

function IsTutorialStateKnown() return Tutorial().known end
function IsTutorialEnabled() return Tutorial().known and Tutorial().enabled end
function IsTutorialIntroQuestRewarded() return Tutorial().introRewarded end
function IsTutorialLessonDone(id) return Tutorial().done[id] == true end

function CompleteTutorialLesson(id)
	print("CompleteTutorialLesson", id)
	Tutorial().done[id] = true
end

function SetTutorialEnabled(enabled)
	print("SetTutorialEnabled", enabled)
	Tutorial().enabled = enabled
	UiTest.FireEvent("TUTORIAL_STATE_CHANGED")
end

function ResetTutorial()
	print("ResetTutorial")
	Tutorial().done = {}
	Tutorial().enabled = true
	UiTest.FireEvent("TUTORIAL_STATE_CHANGED")
end

function GetPlayerPosition() return Tutorial().x, Tutorial().y, Tutorial().z end
function IsInQuestArea(questId) return Tutorial().inQuestArea end
function GetQuestKillProgress(questId) return Tutorial().kills end
function GetActiveClassId() return Tutorial().class end
function IsPlayerInCombat() return Tutorial().combat end
function IsPlayerSitting() return Tutorial().sitting end
function IsPlayerGliding() return Tutorial().gliding end
function IsInInstance() return Tutorial().instance end
function IsPlayerSpellKnown(spellId) return Tutorial().spells[spellId] == true end

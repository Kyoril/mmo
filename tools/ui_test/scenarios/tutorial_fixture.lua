-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- Shared by the tutorial_* scenarios: a new character with the tutorial on. A scenario describes the
-- situation in UiTest.data.tutorial and then calls TutorialScenario_Enter().
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")

UiTest.data.units.player.level = 1
UiTest.data.units.player.alive = true
UiTest.data.units.player.availableAttributePoints = 0
UiTest.data.units.player.talentPoints = 0
UiTest.data.units.target = nil
UiTest.FireEvent("PLAYER_TARGET_CHANGED")
UiTest.data.tutorial.enabled = true

-- The items of the shared fixture are icons only and would count as better equipment.
function GetInventorySlotItem() return nil end

local keys = { MOVEFORWARD = "W", TOGGLEWORLDMAP = "M", TOGGLECHARACTERWINDOW = "C" }
local previousKeysForBinding = GetKeysForBinding
function GetKeysForBinding(binding)
	return keys[binding] and { keys[binding] } or previousKeysForBinding(binding)
end

-- Quest 1 in the log, as tracker and tutorial see it.
local quests, objective = {}, ""
function GetNumQuestLogEntries() return #quests end
function GetQuestLogEntry(index) return quests[index + 1] end
function QuestLogSelectQuest() end
function GetQuestLogSelection() return 0 end
function GetQuestObjectiveCount() return #quests end
function GetQuestObjectiveText() return objective end
function GetQuestLogTimeLeft() return 0 end
function IsQuestAllowedForClass() return true end
function IsClassUnlockQuest() return false end

function TutorialScenario_AddQuest(kills)
	UiTest.data.tutorial.kills = kills
	quests = { { id = 1, status = kills >= 10 and 1 or 3, quest = { title = Localize("TUTORIAL_AREA_TITLE") } } }
	objective = "Boar: " .. kills .. "/10"
	UiTest.FireEvent("QUEST_LOG_UPDATE")
end

-- Enters the world and skips the time without hints after it, so a screenshot shows the hint at once.
function TutorialScenario_Enter()
	UiTest.FireEvent("PLAYER_ENTER_WORLD")
	ZoneText:Hide()
	ZoneSubText:Hide()

	local getTime = GetTime
	function GetTime() return getTime() + 60000 end
end

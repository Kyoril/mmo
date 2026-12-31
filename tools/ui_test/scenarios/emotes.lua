-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The emote window with every emote of the game. Try it from outside:
--   ui_test.ps1 cmd "lua EmoteList_SearchField:SetText('hallo')" "screenshot search.png"
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")

local german = UiTest.locale == "deDE"
local emotes = {}
local function Add(id, kind, icon, commands, name, keywords, germanName, germanKeywords)
	table.insert(emotes, { id = id, type = kind, commands = commands, command = commands:match("%S+") or "",
		name = german and germanName or name, keywords = german and germanKeywords or keywords,
		icon = "Interface/Icons/Emotes/Emote_" .. icon .. ".htex" })
end
Add(1, 0, "Wave", "wave hello hi", "Wave", "greet goodbye", "Winken", "hallo grüßen")
Add(2, 0, "Bow", "bow", "Bow", "greet respect", "Verbeugen", "verneigen respekt")
Add(3, 0, "Dance", "dance", "Dance", "party music", "Tanzen", "feiern musik")
Add(4, 1, "Sit", "sit", "Sit", "rest seat", "Hinsetzen", "ausruhen boden")
Add(5, 1, "Sleep", "sleep lay", "Sleep", "rest nap", "Schlafen", "ausruhen müde")
Add(6, 1, "Kneel", "kneel", "Kneel", "pray honor", "Knien", "beten ehre")
Add(7, 2, "Happy", "happy smile", "Happy", "joy face", "Fröhlich", "freude gesicht")
Add(8, 2, "Sad", "sad frown", "Sad", "cry face", "Traurig", "weinen gesicht")
Add(9, 2, "Angry", "angry", "Angry", "rage face", "Wütend", "zorn gesicht")
Add(10, 3, "RelaxedIdle", "", "Relaxed Idle", "casual stand", "Entspannt stehen", "lässig")
Add(12, 4, "ChangePose", "changepose", "Change Pose", "switch", "Pose wechseln", "haltung")

function GetNumEmotes() return #emotes end
function GetEmoteInfo(index) return emotes[index] end
function PickupEmote(id) UiTest.pickedEmote = id end
function DoEmote(id) UiTest.performedEmote = id end

UiTest.FireEvent("EMOTES_CHANGED")
EmoteList_Toggle()

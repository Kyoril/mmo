-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The name on the character creation screen: too short and taken names lock the button, the realm is asked
-- once after the last change, and late answers about another name are ignored. Run with --glue; any
-- deviation is an error in status.json.
dofile(UiTest.scenarioDir .. "glue.lua")

local asked = {}
function CheckCharacterName(name) table.insert(asked, name) end
local created = 0
function CreateCharacter() created = created + 1 end

local function Expect(status, canCreate, what)
	local text = NewCharacterNameStatus:GetText()
	local expected = status and Localize("CHAR_NAME_STATUS_" .. status) or ""
	if text ~= expected or CharCreateSubmitButton:IsEnabled(false) ~= canCreate then
		error("glue_create_name: " .. what .. ": '" .. text .. "', button " .. tostring(CharCreateSubmitButton:IsEnabled(false)))
	end
end

local function ExpectAsked(count, what)
	if #asked ~= count then
		error("glue_create_name: " .. what .. ": the realm was asked " .. #asked .. " times")
	end
end

CharCreate_Show()
CharCreate_ShowCustomizationPage()
Expect(nil, false, "an empty name")

NewCharacterNameBox:SetText("Ab")
Expect("TOO_SHORT", false, "a short name")
CharCreate_OnUpdate(CharCreate, 1)
ExpectAsked(0, "a short name")
CharCreate_Submit()
if created ~= 0 then error("glue_create_name: the enter key created a character with a short name") end

NewCharacterNameBox:SetText("Abc")
CharCreate_OnUpdate(CharCreate, 0.3)
NewCharacterNameBox:SetText("Abcd")
CharCreate_OnUpdate(CharCreate, 0.3)
ExpectAsked(0, "still typing")
CharCreate_OnUpdate(CharCreate, 0.3)
CharCreate_OnUpdate(CharCreate, 1)
ExpectAsked(1, "stopped typing")
Expect(nil, true, "no answer yet")

UiTest.FireEvent("CHAR_NAME_CHECKED", "Abc", 1)
Expect(nil, true, "an answer about an older name")
UiTest.FireEvent("CHAR_NAME_CHECKED", "Abcd", 0)
Expect("AVAILABLE", true, "a free name")

NewCharacterNameBox:SetText("Kyoril")
UiTest.FireEvent("CHAR_NAME_CHECKED", "Kyoril", 1)
Expect("IN_USE", false, "a taken name")
CharCreate_Submit()
if created ~= 0 then error("glue_create_name: a taken name was sent to the realm") end

NewCharacterNameBox:SetText("Kyorila")
Expect(nil, true, "changing a taken name")
CharCreate_Submit()
if created ~= 1 then error("glue_create_name: a usable name was not sent to the realm") end
UiTest.FireEvent("CHAR_CREATION_FAILED", 2)
GlueDialog_Hide()
Expect("IN_USE", false, "the realm refused the name on creation")

print("glue_create_name: all cases passed")

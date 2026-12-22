-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Creating a character with 0, 1 and 5 existing ones: the refreshed list must open on the new character
-- (name, preview, card and the "Enter World" target), a failed or cancelled creation must keep the old
-- selection. Run with --glue; any deviation is an error in status.json.
dofile(UiTest.scenarioDir .. "glue.lua")

local characters = {}
local selected = -1
local nextGuid = 100

function GetNumCharacters() return #characters end
function GetCharacterInfo(i) return characters[i + 1] end
function GetCharacterZoneName() return "" end
function GetInitialCharacterIndex() return #characters > 0 and 0 or -1 end
function SelectCharacter(i) selected = i end
function CreateCharacter() end

local function MakeCharacter(name)
	nextGuid = nextGuid + 1
	return { guid = nextGuid, name = name, level = 1, classId = 1, raceId = 0, gender = 1 }
end

local function Expect(condition, what)
	if not condition then
		error("glue_create_character: " .. what)
	end
end

local function ExpectSelected(index, case)
	local character = characters[index + 1]
	Expect(selected == index, case .. ": Enter World targets index " .. selected .. ", expected " .. index)
	Expect(UiTest.previewIndex == index, case .. ": the preview shows another character")
	Expect(CharSelectSpotlight:GetText() == character.name, case .. ": the header shows " .. CharSelectSpotlight:GetText())

	local checked = 0
	for i = 1, 5 do
		local card = _G["CharCard" .. i]
		if card:IsVisible() and card:IsChecked() then
			checked = checked + 1
			Expect(card:GetChild(1):GetText() == character.name, case .. ": another card is highlighted")
		end
	end
	Expect(checked == 1, case .. ": " .. checked .. " cards are highlighted")
end

for _, existing in ipairs({ 0, 1, 5 }) do
	local case = existing .. " existing"
	characters = {}
	for i = 1, existing do
		characters[i] = MakeCharacter("Older" .. i)
	end
	CharSelect_ForgetNewCharacter()
	CharList_Show()

	if existing > 0 then
		-- Not the first one, so that falling back to it shows
		CharSelect_SelectIndex(existing - 1)

		-- Cancelled before anything was sent
		CharCreate_Show()
		CharList_Show()
		ExpectSelected(existing - 1, case .. ", cancelled")

		-- Refused by the realm
		CharCreate_Show()
		NewCharacterNameBox:SetText("Taken")
		CharCreate_Submit()
		UiTest.FireEvent("CHAR_CREATION_FAILED", 1)
		GlueDialog_Hide()
		CharList_Show()
		ExpectSelected(existing - 1, case .. ", failed")
	end

	-- Created. The realm's list is sorted by the client, so the new one may come first or last.
	for _, position in ipairs({ 1, #characters + 1 }) do
		CharCreate_Show()
		NewCharacterNameBox:SetText("Veylora")
		CharCreate_Submit()
		local position = math.min(position, #characters + 1)
		table.insert(characters, position, MakeCharacter("Veylora"))
		GlueDialog_Hide()
		CharList_Show()
		ExpectSelected(position - 1, case .. ", created at " .. position)

		-- A plain refresh afterwards keeps the selection
		CharList_Show()
		ExpectSelected(position - 1, case .. ", refreshed")
	end
end

print("glue_create_character: all cases passed")

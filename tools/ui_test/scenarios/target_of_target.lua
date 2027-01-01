-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The target's target next to the target frame, with a party, the target's debuff row below and a
-- name that is too long for the frame. Checks the states that depend on the real frames.
dofile(UiTest.scenarioDir .. "wayfinder_hud.lua")

local units = UiTest.data.units
units.target.guid, units.target.guidString = 0x20001, "0x20001"
local function tank(data)
	data.guid = data.guid or 0x30001
	return UiTest.MakeUnit(data)
end

units.targettarget = tank({ name = "Brynja", level = 14, health = 880, maxHealth = 1100 })
TargetOfTargetFrame_Update()
assert(TargetOfTargetFrame:IsVisible(), "hidden")
assert(TargetOfTargetName:GetText() == "Brynja", "name: " .. tostring(TargetOfTargetName:GetText()) .. " width " .. TargetOfTargetName:GetWidth())

SetCVar("ShowTargetOfTarget", "0")
TargetOfTargetFrame_Update()
assert(not TargetOfTargetFrame:IsVisible(), "switched off, but visible")
SetCVar("ShowTargetOfTarget", "1")

units.targettarget = tank({ guid = 0x30002, name = "Hohepriesterin Seraphine von Haven", level = 40, health = 210, maxHealth = 640, friendly = false, hostile = true })
TargetOfTargetFrame_Update()
assert(TargetOfTargetLevelSkull:IsVisible(), "no skull for a hostile unit far above the player")
assert(TargetOfTargetName:GetText():match("%.%.%.$"), "long name not shortened: " .. TargetOfTargetName:GetText())

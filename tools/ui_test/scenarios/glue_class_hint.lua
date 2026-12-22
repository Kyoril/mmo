-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Character creation with each class chosen in turn: every one has a hint, and it changes with the class.
-- Ends on the warrior. Run with --glue.
dofile(UiTest.scenarioDir .. "glue.lua")
CharCreate_Show()

local seen = {}
for _, class in ipairs({ 0, 2, 3, 4, 1 }) do
	OnClassChange_Clicked({ id = class })
	local text = CharClassHint:GetText()
	if text == "" or seen[text] then
		error("glue_class_hint: class " .. class .. " has no hint of its own")
	end
	seen[text] = true
end

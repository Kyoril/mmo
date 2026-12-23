-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The character window with an attribute in every state of the stages (0, 3, 5, 12 and 15 assigned
-- points) and the tooltip of the attribute with the most effects. Other states with the live app, e.g.
--   cmd "lua ShowAttributeTooltip(1, 12, 'Acolyte')"   row, assigned points, class
dofile(UiTest.scenarioDir .. "world.lua")
ShowUIPanel(CharacterWindow)
CharacterWindowTitle:SetText(GetUnit("player"):GetName())

-- In the first frame the minimap has no position yet: it takes a cursor at 0, 0 for its own and hides
-- the tooltip.
function GetCursorPosition()
	return { x = -1, y = -1 }
end
ZoneText:Hide()
ZoneSubText:Hide()

function ShowAttributeTooltip(rowIndex, points, class)
	local player = GetUnit("player")
	local row = attributeRows[rowIndex]
	player.assignedPoints[row.id] = points or player.assignedPoints[row.id]
	player.class = class or player.class
	UiTest.FireEvent("PLAYER_ATTRIBUTES_CHANGED")
	CharacterWindow_StatLabel_OnEnter(row.label, row.id)
end

local FORTITUDE_ROW = 3
ShowAttributeTooltip(FORTITUDE_ROW)

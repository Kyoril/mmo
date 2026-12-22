-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- The character window with the attribute list and the tooltip of the attribute with the most
-- effects. In game the tooltip opens below the hovered row; here it stands beside the window, so
-- that all rows stay visible.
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

local FORTITUDE_ROW = 3
local row = attributeRows[FORTITUDE_ROW]
CharacterWindow_StatLabel_OnEnter(row.label, row.id)
GameTooltip:ClearAnchors()
GameTooltip:SetAnchor(AnchorPoint.TOP, AnchorPoint.TOP, CharacterWindow, 0)
GameTooltip:SetAnchor(AnchorPoint.LEFT, AnchorPoint.RIGHT, CharacterWindow, 16)

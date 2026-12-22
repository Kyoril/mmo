-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Zooming the character on the creation screen: the wheel and the buttons stay between the whole body and
-- the head framing, and an own zoom survives cycling an option. Run with --glue; any deviation is an error
-- in status.json.
dofile(UiTest.scenarioDir .. "glue.lua")

function CycleCustomizationProperty() end

local function ExpectCamera(distance, offset, what)
	local zoom = tonumber(CharCreateModel:GetProperty("Zoom"))
	local height = tonumber(CharCreateModel:GetProperty("OffsetY"))
	if math.abs(zoom - distance) > 0.002 or math.abs(height - offset) > 0.002 then
		error("glue_create_zoom: " .. what .. ": camera at " .. zoom .. " / " .. height)
	end
end

local function Cycle()
	CustomizationPropertyButton_Cycle(CharCreatePropertyList:GetChild(0), true)
end

CharCreate_Show()
ExpectCamera(5.0, 1.0, "the first page shows the whole body")
CharCreate_OnMouseWheel(CharCreate, -1)
ExpectCamera(5.0, 1.0, "no further away than the whole body")
CharCreate_OnMouseWheel(CharCreate, 1)
ExpectCamera(4.5875, 1.0525, "one notch closer")
CharCreate_OnMouseWheel(CharCreate, 20)
ExpectCamera(2.25, 1.35, "no closer than the head")

CharCreate_ShowCustomizationPage()
ExpectCamera(2.25, 1.35, "the appearance page shows the head")
CharCreate_OnMouseWheel(CharCreate, -20)
Cycle()
ExpectCamera(5.0, 1.0, "an own zoom survives cycling an option")

CharCreate_ShowSelectionPage()
CharCreate_ShowCustomizationPage()
Cycle()
ExpectCamera(2.25, 1.35, "changing the page returns to the automatic framing")

print("glue_create_zoom: all cases passed")

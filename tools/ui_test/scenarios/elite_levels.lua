-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")
local target = UiTest.MakeUnit({
	name = "Abbey Sentinel", level = 11, health = 640, maxHealth = 900,
	hostile = true, friendly = false, elite = true
})
UiTest.data.units.target = target

local function checkLevel(level, elite)
	target.level = level
	target.elite = elite
	UiTest.FireEvent("PLAYER_TARGET_CHANGED")
	if GameUITheme and GameUITheme.Wayfinder then
		assert(TargetEliteLevelBadge:IsVisible() == elite)
		assert(TargetLevelBadge:IsVisible() ~= elite)
		if elite then
			assert(TargetEliteLevelSkull:IsVisible() == (level >= 20))
		end
	else
		assert(TargetPortraitEliteLevel:IsVisible() == elite)
		assert(TargetPortraitLevel:IsVisible() ~= elite)
	end
end
checkLevel(11, true)
checkLevel(11, false)
checkLevel(22, false)
checkLevel(22, true)
checkLevel(10, true)

-- NameplateFrame creates its children from the same templates in the client.
local A = AnchorPoint
local function plate(offset, title, elite)
	local bar = NameplateHealthBarTemplate:Clone()
	GameParent:AddChild(bar)
	bar:SetAnchor(A.H_CENTER, A.H_CENTER, GameParent, offset)
	bar:SetAnchor(A.TOP, A.TOP, GameParent, 320)
	bar:SetProgress(0.76)
	local caption = NameplateNameTemplate:Clone()
	GameParent:AddChild(caption)
	caption:SetAnchor(A.H_CENTER, A.H_CENTER, bar, 0)
	caption:SetAnchor(A.BOTTOM, A.TOP, bar, -4)
	caption:SetText(title)
	local label = (elite and NameplateEliteLevelTemplate or NameplateLevelTemplate):Clone()
	GameParent:AddChild(label)
	label:SetAnchor(A.LEFT, A.RIGHT, bar, 6)
	label:SetAnchor(A.V_CENTER, A.V_CENTER, bar, 0)
	label:SetText("10")
	label:Disable()
end
plate(-220, "Oathbound Remains", false)
plate(220, "Abbey Sentinel", true)


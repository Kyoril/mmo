-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The buyback list of a vendor: one item and a stack of 20, both for 40 silver in total.
dofile(UiTest.scenarioDir .. "wayfinder_windows.lua")

local stockItemInfo = GetVendorItemInfo
function GetVendorNumBuybackItems() return 2 end
function GetVendorBuybackItemInfo(index)
	local item, icon = stockItemInfo(index)
	return item, icon, 4000, index == 1 and 20 or 1
end
VendorFrame_ToggleBuyback()

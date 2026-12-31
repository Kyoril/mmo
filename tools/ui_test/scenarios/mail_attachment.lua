-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- A mail with a stack attached, opened for reading. Taking the item prints "TakeMailItem <mail> <attachment>";
-- "lua MailFrame_ShowSend()" and "lua MailFrame_AttachItem(23)" show the attachment of a mail being written.
dofile(UiTest.scenarioDir .. "wayfinder_windows.lua")
HideUIPanel(VendorFrame)

function GetMailAttachmentCount() return 5 end
function TakeMailItem(mail, attachment) print("TakeMailItem " .. mail .. " " .. attachment) end
function PickupContainerItem(slot) print("PickupContainerItem " .. tostring(slot)) end
function GetInventorySlotItem(unit, slot)
	if slot ~= 23 then return nil end
	return {
		GetId = function() return 4 end, GetName = function() return "Ashen Quarterstaff" end, GetQuality = function() return 2 end,
		GetIcon = function() return "Interface/Icons/Items/ashen_quarterstaff_icon.htex" end,
		GetStackCount = function() return 1 end, IsUsable = function() return true end,
		GetSpell = function() return nil end,
	}
end

ShowUIPanel(MailFrame)
MailFrame_ShowInbox()
MailFrame_ShowMailRead(0)

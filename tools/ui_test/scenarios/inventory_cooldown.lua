-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Usable items with a running cooldown in the inventory, the character window (chest) and the bank. The app does not
-- draw the dark sweep, only the time and the stack count.
dofile(UiTest.scenarioDir .. "inventory_fixture.lua")

-- spell id -> remaining and total seconds
local cooldowns = { [15] = { 42.0, 60.0 }, [16] = { 95.0, 180.0 }, [17] = { 2.3, 60.0 } }
function GetSpellOwnCooldownRemaining(id) return cooldowns[id] and cooldowns[id][1] or 0 end
function GetSpellOwnCooldownDuration(id) return cooldowns[id] and cooldowns[id][2] or 0 end

-- For the tooltip.
function GetSpellDescription() return "Restores health." end
function GetSpellEffectiveCooldown(id) return cooldowns[id] and cooldowns[id][2] * 1000 or 0 end

local function WithUseSpell(item, spellId)
	return setmetatable({
		GetSpell = function(_, index) return index == 0 and { id = spellId, level = 1 } or nil end,
		GetSpellTriggerType = function(_, index) return index == 0 and "ON_USE" or nil end,
	}, { __index = item })
end

-- The first items of the bank are copies of those in the backpack.
local BANK_ITEMS = { [65319] = GetBackpackSlot(0), [65320] = GetBackpackSlot(1), [65321] = GetBackpackSlot(3) }
local USE_SPELLS = {
	[GetBackpackSlot(0)] = 15, [GetBackpackSlot(1)] = 16, [GetBackpackSlot(2)] = 17, [GetBackpackSlot(13)] = 15,
	[65284] = 16, [65319] = 15, [65320] = 16,
}
local previousItem = GetInventorySlotItem
function GetInventorySlotItem(unit, slot)
	local item = previousItem(unit, BANK_ITEMS[slot] or slot)
	return item and USE_SPELLS[slot] and WithUseSpell(item, USE_SPELLS[slot]) or item
end

UiTest.ShowInventory({ bagSlots = 4, bags = { [0] = 8, 8, 0, 0 }, realmBagSlots = 0, fill = 0.85, money = 7284735 })
ShowUIPanel(CharacterWindow)
UiTest.FireEvent("BANK_SHOW")

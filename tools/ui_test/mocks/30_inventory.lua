-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- Inventory: bags and bag slots. UiTest.data.bags[i] and UiTest.data.realmBags[i] are the slot counts of the
-- bags (0-based like the client; 0 or nil = no bag), UiTest.data.numBagSlots and numRealmBagSlots how many bag
-- slots are unlocked. Items are not mocked here: GetInventorySlotItem & co. still return nil, see
-- scenarios/inventory_fixture.lua.

UiTest.data.bags = { [0] = 12, [1] = 8, [2] = 0, [3] = 0 }
UiTest.data.realmBags = {}
UiTest.data.numBagSlots = 4
UiTest.data.numRealmBagSlots = 0

BAG_SLOT_CHARACTER = 0
BAG_SLOT_REALM = 1

local FIRST_BAG_SLOTS = 4       -- unlocked from the start
local BAG_SLOT_IDS = { [0] = 65299, 65300, 65301, 65302, 65367, 65368, 65369, 65370 }
local REALM_BAG_SLOT_IDS = { [0] = 65371, 65372, 65373, 65374 }
local BAG_SLOT_PRICES = { 5000, 20000, 100000, 250000 }
local REALM_BAG_SLOT_PRICES = { 100000, 500000, 1000000, 2000000 }

function GetContainerNumSlots(container)
	return UiTest.data.bags[container] or 0
end

function GetNumBagSlots() return UiTest.data.numBagSlots end
function GetNumRealmBagSlots() return UiTest.data.numRealmBagSlots end
function IsLootToRealmBags() return UiTest.data.lootToRealmBags == true end

function SetLootToRealmBags(enabled)
	print("SetLootToRealmBags", enabled)
	UiTest.data.lootToRealmBags = enabled
end

function GetBagSlotId(index) return BAG_SLOT_IDS[index] or -1 end
function GetRealmBagSlotId(index) return REALM_BAG_SLOT_IDS[index] or -1 end

function GetSlotContainerSize(slotId)
	for index, id in pairs(BAG_SLOT_IDS) do
		if id == slotId then return UiTest.data.bags[index] or 0 end
	end
	for index, id in pairs(REALM_BAG_SLOT_IDS) do
		if id == slotId then return UiTest.data.realmBags[index] or 0 end
	end
	return 0
end

function GetNextBagSlotPrice(kind)
	if kind == BAG_SLOT_REALM then
		return REALM_BAG_SLOT_PRICES[UiTest.data.numRealmBagSlots + 1] or 0
	end
	return BAG_SLOT_PRICES[UiTest.data.numBagSlots - FIRST_BAG_SLOTS + 1] or 0
end

function BuyBagSlot(kind)
	local price = GetNextBagSlotPrice(kind)
	if price == 0 then
		UiTest.FireEvent("GAME_ERROR", "ERR_BAG_SLOT_ALL_BOUGHT")
	elseif price > UnitMoney("player") then
		UiTest.FireEvent("GAME_ERROR", "ERR_BAG_SLOT_NOT_ENOUGH_MONEY")
	else
		local count = kind == BAG_SLOT_REALM and "numRealmBagSlots" or "numBagSlots"
		UiTest.data[count] = UiTest.data[count] + 1
		UiTest.data.money = UiTest.data.money - price
		UiTest.FireEvent("BAG_SLOTS_CHANGED")
		UiTest.FireEvent("MONEY_CHANGED")
	end
end

-- No spell has a cooldown running, see scenarios/inventory_cooldown.lua.
function GetSpellOwnCooldownRemaining() return 0 end
function GetSpellOwnCooldownDuration() return 0 end

-- No bank bags.
function GetBankBagNumSlots() return 0 end
function GetNumBankBagSlots() return 0 end
function GetNextBankBagSlotPrice() return 0 end

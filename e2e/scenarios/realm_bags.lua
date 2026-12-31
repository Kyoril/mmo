-- e2e-own-character: rba
--
-- Bought bag slots, and realm bags that pass from one character of an account to another at once. The rules of what may
-- go where have unit tests. Only real servers show that slots, bags, items and gold are in the database, and that the next
-- character waits until the last one is written: without that wait this scenario loses gold or items.

-- No other scenario may count these items: whatever is left in the realm bags after a failure belongs to them as well.
local OWN_BAG_ITEM, REALM_BAG_ITEM, FEATHER, FOX_TAIL = 9, 38, 188, 187
local MAIN, FIRST_EXTRA_BAG, FIRST_REALM_BAG, BAG_SLOTS_END = 255, 87, 91, 95
local MAX_BAG_SIZE = 36
local PACK_START, PACK_SIZE = 23, 16
local CHARACTER_PRICES, REALM_PRICES = { 5000, 20000, 100000, 250000 }, { 100000, 500000, 1000000, 2000000 }
local OK, NOT_ENOUGH_MONEY, OUT_OF_DATE = 0, 2, 3

local FIRST = MyCharacterName()
local SECOND = FIRST:sub(1, -2) .. "b"

local function Eventually(condition, what)
	Assert(WaitUntil(condition, 10000, what), what)
end

local function Play(name)
	Assert(PlayCharacter(name), name .. " should get into the world")
	Eventually(function() return UnitExists(Me()) and GetMoney() >= 0 end, name .. " is there")
	Assert(MyCharacterName() == name, "should play " .. name .. ", but plays " .. MyCharacterName())
end

-- Finds an item in the backpack and moves it.
local function MoveFromPack(item, bag, slot)
	local from
	Eventually(function()
		for index = 0, PACK_SIZE - 1 do
			if GetBackpackItem(index) == item then from = PACK_START + index end
		end
		return from ~= nil
	end, "item " .. item .. " is in the backpack")
	MoveItem(MAIN, from, bag, slot)
	Eventually(function() return GetItemAt(bag, slot) == item end, "item " .. item .. " is in slot " .. slot .. " of bag " .. bag)
end

local function ExpectAnswer(result, what)
	Eventually(function() return LastBuyBagSlotResult() == result end, what .. " is answered with " .. result)
end

local function ClearPack()
	GM.ClearInventory()
	Eventually(function()
		for slot = PACK_START, PACK_START + PACK_SIZE - 1 do
			if GetItemAt(MAIN, slot) ~= 0 then return false end
		end
		return true
	end, "the backpack is empty")
end

-- Destroys an item in one of the bags or bag slots. The command for that only knows the backpack.
local function Destroy(bag, slot)
	local item = GetItemAt(bag, slot)
	if item == 0 then return end
	MoveItem(bag, slot, MAIN, PACK_START)
	Eventually(function() return GetItemAt(MAIN, PACK_START) == item and GetItemAt(bag, slot) == 0 end, "left over item " .. item .. " is in the backpack")
	ClearPack()
end

-- A run that stopped halfway leaves items behind: in the realm bags of the account, and with a character the runner uses again.
local function RemoveLeftovers()
	Eventually(function()
		for bag = FIRST_EXTRA_BAG, BAG_SLOTS_END - 1 do
			if GetItemAt(MAIN, bag) == -1 then return false end
			for slot = 0, MAX_BAG_SIZE - 1 do
				if GetItemAt(bag, slot) == -1 then return false end
			end
		end
		return true
	end, "all items are known")
	ClearPack()
	for bag = FIRST_EXTRA_BAG, BAG_SLOTS_END - 1 do
		for slot = 0, MAX_BAG_SIZE - 1 do Destroy(bag, slot) end
		Destroy(MAIN, bag)
	end
end

-- The second character has some gold of its own. The first one is entered again afterwards, so that it is the one to be saved below.
RemoveLeftovers()
Play(SECOND)
RemoveLeftovers()
local secondExtra = GetBagSlotCount("character")
local secondMoney = GetMoney() + 7
GM.GiveMoney(7)
Eventually(function() return GetMoney() == secondMoney end, "the gold of the second character")
Play(FIRST)

-- Slots stay bought: those of the account in every run on the same stack, those of the character if the runner repeats this.
local extra = GetBagSlotCount("character")
Assert(extra < #CHARACTER_PRICES, "the character has all bag slots already")
local EXTRA_BAG, CHARACTER_PRICE = FIRST_EXTRA_BAG + extra, CHARACTER_PRICES[extra + 1]
local bought = GetBagSlotCount("realm")
Assert(bought < #REALM_PRICES, "the account has all realm slots already, bring the stack up again")
local REALM_BAG, REALM_PRICE = FIRST_REALM_BAG + bought, REALM_PRICES[bought + 1]

-- Nothing is sold on credit.
if GetMoney() < REALM_PRICE then
	BuyBagSlot("realm", bought)
	ExpectAnswer(NOT_ENOUGH_MONEY, "a purchase without gold")
else
	Log("The character has gold from an earlier attempt, so the purchase without gold is left out")
end

-- A double click buys one slot.
local money = GetMoney() + CHARACTER_PRICE + 2 * REALM_PRICE
GM.GiveMoney(CHARACTER_PRICE + 2 * REALM_PRICE)
Eventually(function() return GetMoney() == money end, "the gold for the slots")
BuyBagSlot("character", extra)
ExpectAnswer(OK, "the character slot")
BuyBagSlot("realm", bought)
BuyBagSlot("realm", bought)
ExpectAnswer(OUT_OF_DATE, "the second click")
money = money - CHARACTER_PRICE - REALM_PRICE
Eventually(function() return GetMoney() == money end, "both slots are paid once")
Assert(GetBagSlotCount("character") == extra + 1 and GetBagSlotCount("realm") == bought + 1, "one more slot of each kind should be unlocked")

GM.AddItem(OWN_BAG_ITEM, 1)
GM.AddItem(REALM_BAG_ITEM, 1)
GM.AddItem(FEATHER, 2)
GM.AddItem(FOX_TAIL, 3)
MoveFromPack(OWN_BAG_ITEM, MAIN, EXTRA_BAG)
MoveFromPack(REALM_BAG_ITEM, MAIN, REALM_BAG)
MoveFromPack(FEATHER, EXTRA_BAG, 1)
MoveFromPack(FOX_TAIL, REALM_BAG, 2)

-- The choice where loot goes belongs to the account, too.
SetLootToRealmBags(true)
Eventually(IsLootToRealmBags, "loot goes into the realm bags")

-- At once: the logout is what saves the items, and the next character asks for them while that is being written.
Play(SECOND)
Eventually(function() return GetItemAt(REALM_BAG, 2) == FOX_TAIL end, "the second character has the item in the realm bag")
Assert(GetItemAt(MAIN, REALM_BAG) == REALM_BAG_ITEM and GetItemCount(REALM_BAG_ITEM) == 1, "the second character should have the realm bag, once")
Assert(GetItemCount(FOX_TAIL) == 3, "the second character should have 3 fox tails, has " .. GetItemCount(FOX_TAIL))
Assert(GetBagSlotCount("realm") == bought + 1, "the realm slot should be unlocked for the second character")
Assert(IsLootToRealmBags(), "loot should go into the realm bags for the second character as well")
Assert(GetBagSlotCount("character") == secondExtra, "the character slot belongs to the first character")
Assert(GetItemAt(MAIN, EXTRA_BAG) == 0 and GetItemCount(FEATHER) == 0, "the character bag belongs to the first character")
Assert(GetMoney() == secondMoney, "the second character should have its own gold, " .. secondMoney .. ", has " .. GetMoney())

MoveItem(REALM_BAG, 2, MAIN, PACK_START)
Eventually(function() return GetBackpackItem(0) == FOX_TAIL and GetItemAt(REALM_BAG, 2) == 0 end, "the item is taken out")

-- Off again, because the other scenarios of the stack share the account. The first character has to find that.
SetLootToRealmBags(false)
Eventually(function() return not IsLootToRealmBags() end, "loot goes into the own bags again")

Play(FIRST)
Eventually(function() return GetItemAt(EXTRA_BAG, 1) == FEATHER end, "the character bag and its content survive")
Assert(GetItemAt(MAIN, EXTRA_BAG) == OWN_BAG_ITEM and GetItemCount(FEATHER) == 2, "the character bag should be as it was")
Assert(GetBagSlotCount("character") == extra + 1 and GetBagSlotCount("realm") == bought + 1, "both slots should stay unlocked")
Assert(GetMoney() == money, "the first character should have " .. money .. " copper, has " .. GetMoney())
Assert(GetItemAt(MAIN, REALM_BAG) == REALM_BAG_ITEM and GetItemAt(REALM_BAG, 2) == 0, "the realm bag should be there and empty")
Assert(not IsLootToRealmBags(), "the first character should find the option switched off")
Assert(GetItemCount(REALM_BAG_ITEM) == 1, "the realm bag should exist once, the first character has " .. GetItemCount(REALM_BAG_ITEM))
Assert(GetItemCount(FOX_TAIL) == 0, "the item was taken out, but the first character has " .. GetItemCount(FOX_TAIL))

Play(SECOND)
Eventually(function() return GetBackpackItem(0) == FOX_TAIL end, "the item stays with the second character")
Assert(GetItemCount(FOX_TAIL) == 3, "the item should exist once, the second character has " .. GetItemCount(FOX_TAIL))

-- All scenarios of the stack share the account, so the realm bags are left empty.
MoveItem(MAIN, REALM_BAG, MAIN, PACK_START + 1)
Eventually(function() return GetBackpackItem(1) == REALM_BAG_ITEM and GetItemAt(MAIN, REALM_BAG) == 0 end, "the realm bag is taken out")

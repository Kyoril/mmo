-- e2e-own-character: rba
--
-- Bought bag slots, and realm bags that pass from one character of an account to another at once. The rules of what may
-- go where have unit tests. Only real servers show that slots, bags, items and gold are in the database, and that the next
-- character waits until the last one is written: without that wait this scenario loses gold or items.

local BROWN_POUCH, LINEN_BAG, MEAT, CLOTH = 9, 157, 1, 68
local MAIN, EXTRA_BAG, FIRST_REALM_BAG = 255, 87, 91
local PACK_START, PACK_SIZE = 23, 16
local CHARACTER_PRICE, REALM_PRICES = 5000, { 100000, 500000, 1000000, 2000000 }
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

-- The second character has some gold of its own. The first one is entered again afterwards, so that it is the one to be saved below.
GM.ClearInventory()
Play(SECOND)
GM.ClearInventory()
local secondMoney = GetMoney() + 7
GM.GiveMoney(7)
Eventually(function() return GetMoney() == secondMoney end, "the gold of the second character")
Play(FIRST)

-- The account of the stack keeps its realm bags, so a second run on the same stack buys the next slot.
local bought = GetBagSlotCount("realm")
Assert(bought < #REALM_PRICES, "the account has all realm slots already, bring the stack up again")
local REALM_BAG, REALM_PRICE = FIRST_REALM_BAG + bought, REALM_PRICES[bought + 1]

-- Nothing is sold on credit.
Assert(GetMoney() < CHARACTER_PRICE, "a new character should not have the price of a slot")
BuyBagSlot("realm", bought)
ExpectAnswer(NOT_ENOUGH_MONEY, "a purchase without gold")

-- A double click buys one slot.
local money = GetMoney() + CHARACTER_PRICE + 2 * REALM_PRICE
GM.GiveMoney(CHARACTER_PRICE + 2 * REALM_PRICE)
Eventually(function() return GetMoney() == money end, "the gold for the slots")
BuyBagSlot("character", 0)
ExpectAnswer(OK, "the character slot")
BuyBagSlot("realm", bought)
BuyBagSlot("realm", bought)
ExpectAnswer(OUT_OF_DATE, "the second click")
money = money - CHARACTER_PRICE - REALM_PRICE
Eventually(function() return GetMoney() == money end, "both slots are paid once")
Assert(GetBagSlotCount("character") == 1 and GetBagSlotCount("realm") == bought + 1, "one slot of each kind should be unlocked")

GM.AddItem(BROWN_POUCH, 1)
GM.AddItem(LINEN_BAG, 1)
GM.AddItem(MEAT, 2)
GM.AddItem(CLOTH, 3)
MoveFromPack(BROWN_POUCH, MAIN, EXTRA_BAG)
MoveFromPack(LINEN_BAG, MAIN, REALM_BAG)
MoveFromPack(MEAT, EXTRA_BAG, 1)
MoveFromPack(CLOTH, REALM_BAG, 2)

-- At once: the logout is what saves the items, and the next character asks for them while that is being written.
Play(SECOND)
Eventually(function() return GetItemAt(REALM_BAG, 2) == CLOTH end, "the second character has the item in the realm bag")
Assert(GetItemAt(MAIN, REALM_BAG) == LINEN_BAG, "the second character should have the realm bag")
Assert(GetItemCount(CLOTH) == 3, "the second character should have 3 cloth, has " .. GetItemCount(CLOTH))
Assert(GetBagSlotCount("realm") == bought + 1, "the realm slot should be unlocked for the second character")
Assert(GetBagSlotCount("character") == 0, "the character slot belongs to the first character")
Assert(GetItemAt(MAIN, EXTRA_BAG) == 0 and GetItemCount(MEAT) == 0, "the character bag belongs to the first character")
Assert(GetMoney() == secondMoney, "the second character should have its own gold, " .. secondMoney .. ", has " .. GetMoney())

MoveItem(REALM_BAG, 2, MAIN, PACK_START)
Eventually(function() return GetBackpackItem(0) == CLOTH and GetItemAt(REALM_BAG, 2) == 0 end, "the item is taken out")

Play(FIRST)
Eventually(function() return GetItemAt(EXTRA_BAG, 1) == MEAT end, "the character bag and its content survive")
Assert(GetItemAt(MAIN, EXTRA_BAG) == BROWN_POUCH and GetItemCount(MEAT) == 2, "the character bag should be as it was")
Assert(GetBagSlotCount("character") == 1 and GetBagSlotCount("realm") == bought + 1, "both slots should stay unlocked")
Assert(GetMoney() == money, "the first character should have " .. money .. " copper, has " .. GetMoney())
Assert(GetItemAt(MAIN, REALM_BAG) == LINEN_BAG and GetItemAt(REALM_BAG, 2) == 0, "the realm bag should be there and empty")
Assert(GetItemCount(CLOTH) == 0, "the item was taken out, but the first character has " .. GetItemCount(CLOTH))

Play(SECOND)
Eventually(function() return GetBackpackItem(0) == CLOTH end, "the item stays with the second character")
Assert(GetItemCount(CLOTH) == 3, "the item should exist once, the second character has " .. GetItemCount(CLOTH))

-- All scenarios of the stack share the account: the realm bags are left empty, or the others would count the bag among their items.
MoveItem(MAIN, REALM_BAG, MAIN, PACK_START + 1)
Eventually(function() return GetBackpackItem(1) == LINEN_BAG and GetItemAt(MAIN, REALM_BAG) == 0 end, "the realm bag is taken out")

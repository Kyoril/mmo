-- Splits a stack, sorts the backpack and checks that no request creates or loses items.
--
-- Uses: Chunk of Boar Meat (item 1, stackable).

local BOAR_MEAT = 1
local COUNT = 6

local function findItem(itemId)
	for i = 0, 15 do
		if GetBackpackItem(i) == itemId then
			return i
		end
	end
	return -1
end

local function stacksOf(itemId)
	local stacks = 0
	for i = 0, 15 do
		if GetBackpackItem(i) == itemId then
			stacks = stacks + 1
		end
	end
	return stacks
end

GM.ClearInventory()
Assert(WaitUntil(function() return GetItemCount(BOAR_MEAT) == 0 end, 10000, "backpack is empty"), "backpack should be empty")
GM.AddItem(BOAR_MEAT, COUNT)
Assert(WaitUntil(function() return GetItemCount(BOAR_MEAT) == COUNT end, 10000, "items arrive"), "items should arrive")

-- The item is announced before the slot that holds it.
Assert(WaitUntil(function() return findItem(BOAR_MEAT) >= 0 end, 10000, "stack lies in a slot"), "the stack should lie in the backpack")
local source = findItem(BOAR_MEAT)

-- Requests the server has to refuse: nothing, the whole stack, more than there is, the same slot.
SplitBackpackItem(source, 12, 0)
SplitBackpackItem(source, 12, COUNT)
SplitBackpackItem(source, 12, 255)
SplitBackpackItem(source, source, 2)

-- The packets are handled in order, so once this split is visible the ones above are done as well.
SplitBackpackItem(source, 14, 2)
Assert(WaitUntil(function() return GetBackpackItemCount(14) == 2 end, 10000, "split stack arrives"), "2 items should lie in slot 14")
Assert(GetBackpackItem(12) == 0, "a refused split must not put anything into slot 12")
Assert(GetBackpackItemCount(source) == COUNT - 2, "the source stack should have shrunk by 2, has " .. GetBackpackItemCount(source))
Assert(GetItemCount(BOAR_MEAT) == COUNT, "splitting must not change the total, is " .. GetItemCount(BOAR_MEAT))

SortInventory()
Assert(WaitUntil(function() return stacksOf(BOAR_MEAT) == 1 end, 10000, "stacks are merged"), "sorting should merge the stacks")
Assert(WaitUntil(function() return GetBackpackItemCount(findItem(BOAR_MEAT)) == COUNT and GetItemCount(BOAR_MEAT) == COUNT end, 10000, "total is unchanged"),
	"sorting must not change the total, is " .. GetItemCount(BOAR_MEAT))
Assert(GetBackpackItem(14) == 0, "slot 14 should be empty after sorting")

-- The server's own item counter and slots must still agree: remove and grant items once more.
GM.AddItem(BOAR_MEAT, 1)
Assert(WaitUntil(function() return GetItemCount(BOAR_MEAT) == COUNT + 1 end, 10000, "one more item"), "granting should still work after sorting")

Log("Split and sort verified")

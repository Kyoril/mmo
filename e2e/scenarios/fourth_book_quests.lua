-- e2e-own-character: fbq
-- e2e-timeout: 480
--
-- The Fourth Book (128-132): the line that earns the key to the scriptorium of the Hollow Choir and, behind it,
-- Prior Wystan. Every quest is taken and turned in like a player does it.
--
--   128  three pieces of the key from Oswin, Mereth and Veyr (kill counters, no items)
--   129  10 Grave Wax and 5 Barrow Iron, which drop for this quest only, to Calloran in Haven
--   130  Calloran's own quest: the key struck against the middle stone; the key ring comes from Edwin
--   131  Prior Wystan; 132 the same as a daily, once a day

local Book = dofile(debug.getinfo(1, "S").source:match("^@(.*[/\\])") .. "../shared/fourth_book.lua")
local REMAINS, LABORER, SKELETON = 222, 58, 59

local function Loot(corpse)
	LootUnit(corpse)
	Sleep(600)
	for slot = 0, 5 do
		TakeLootItem(slot)
	end
	Sleep(400)
	ReleaseLoot(corpse)
end

GM.Godmode(true)
Book.OpenTheLine()

-- Without the quest the dead carry neither wax nor iron. Eight kills miss a 50 % drop once in 256 runs.
Book.ToField()
for _ = 1, 4 do
	Book.Slay(REMAINS, Loot)
	Book.Slay(SKELETON, Loot)
end
Assert(GetItemCount(Book.WAX) == 0 and GetItemCount(Book.IRON) == 0, "wax and iron should drop for the quest only")
GM.ClearInventory()

Book.ForgeKey(function()
	local kills = 0
	while GetItemCount(Book.WAX) < 10 and kills < 45 do
		Book.Slay(REMAINS, Loot)
		kills = kills + 1
	end
	Log(kills .. " Oathbound Remains for the wax")
	Assert(GetItemCount(Book.WAX) >= 10, "45 kills should yield ten lumps of wax")
	kills = 0
	while GetItemCount(Book.IRON) < 5 and kills < 35 do
		Book.Slay(kills % 2 == 0 and LABORER or SKELETON, Loot)
		kills = kills + 1
	end
	Log(kills .. " barrow dead for the iron")
	Assert(GetItemCount(Book.IRON) >= 5, "35 kills should yield five pieces of iron")
end)

-- Wystan, first for the story, then for the day.
for _, step in ipairs({ { 131, 3500 }, { 132, 2800 } }) do
	Book.Accept(Book.AtEdwin(), step[1])
	Book.ToField()
	Book.Slay(Book.WYSTAN)
	Book.HandIn(Book.AtEdwin(), step[1], step[2])
end

-- The daily is done for today: he may be slain again, but Edwin has nothing more to give.
local edwin = Book.AtEdwin()
Book.Accept(edwin, 132)
Book.ToField()
Book.Slay(Book.WYSTAN)
edwin = Book.AtEdwin()
local before = GetMoney()
TurnInQuestAt(edwin, 132, 0)
Sleep(4000)
Assert(GetMoney() == before, "the daily should pay once a day")

GM.Godmode(false)
Assert(IsAlive(Me()) and not IsDisconnected(), "the character should survive the scenario")

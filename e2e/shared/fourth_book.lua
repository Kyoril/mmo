-- The way to the key of the Hollow Choir's scriptorium, shared by the scenarios that need it:
--
--   local Book = dofile(debug.getinfo(1, "S").source:match("^@(.*[/\\])") .. "../shared/fourth_book.lua")
--   Book.EarnKey()
--
-- Every quest is taken and turned in at its npc. Bosses are spawned with GM.CreateMonster and killed with
-- GM.KillTarget, which grants real kill credit; the caller says how wax and iron come together.

local Book = {}

Book.EDWIN, Book.CALLORAN = 221, 25
Book.OSWIN, Book.MERETH, Book.VEYR, Book.WYSTAN = 86, 87, 88, 225
Book.WAX, Book.IRON, Book.KEY_RING = 289, 290, 281
Book.STONE, Book.STONE_SOUND = 56, 489

local OPEN = 39
local EDWIN_SPOT, CALLORAN_SPOT, STONE_SPOT = { 104.1, 29.5, 341.25 }, { -689.0, 2.89, 1017.5 }, { -79.1, 14.0, 1076.3 }
local REGISTERS = { { 48, 117.7, 29.6, 339.9 }, { 49, 120.7, 29.6, 350.1 }, { 50, 127.7, 29.6, 341.9 } }
local ABBEY_DEAD = { 222, 223, 224 }

-- Where the character starts: no guard or quest giver near who would strike a spawned creature first.
local FIELD = { GetPosX(Me()), GetPosY(Me()) - 0.6, GetPosZ(Me()) }

function Book.Port(x, y, z)
	GM.Worldport(0, x, y + 0.6, z, 0)
	Assert(WaitUntil(function() return math.abs(GetPosX(Me()) - x) < 4 and math.abs(GetPosZ(Me()) - z) < 4 end, 30000, "arrived"),
		"the worldport should land")
	Sleep(1200)
end

function Book.ToField()
	Book.Port(FIELD[1], FIELD[2], FIELD[3])
end

local function At(entry, spot, what)
	Book.Port(spot[1] + 2, spot[2], spot[3])
	local guid
	Assert(WaitUntil(function() guid = FindNearestUnitByEntry(entry, spot[1], spot[2], spot[3]); return guid ~= nil end, 10000, what),
		what .. " should stand at the usual place")
	return guid
end

function Book.AtEdwin() return At(Book.EDWIN, EDWIN_SPOT, "Edwin Ashcombe") end
function Book.AtCalloran() return At(Book.CALLORAN, CALLORAN_SPOT, "Magister Calloran") end

function Book.Accept(npc, quest)
	AcceptQuestFrom(npc, quest)
	Sleep(800)
end

--- Turns `quest` in at `npc` and proves it paid exactly `copper`: an incomplete quest pays nothing.
function Book.HandIn(npc, quest, copper)
	local before = GetMoney()
	TurnInQuestAt(npc, quest, 0)
	Assert(WaitUntil(function() return GetMoney() ~= before end, 15000, "quest " .. quest .. " pays out"),
		"quest " .. quest .. " should be complete and pay " .. copper .. " copper")
	Assert(GetMoney() == before + copper, "quest " .. quest .. " should pay " .. copper .. " copper, it paid " .. (GetMoney() - before))
	Log("Quest " .. quest .. " turned in")
end

--- Spawns one `entry` at the starting field and kills it. `onCorpse(guid)` runs before the corpse goes.
function Book.Slay(entry, onCorpse)
	local guid = GM.CreateMonster(entry)
	Assert(guid ~= nil, "a creature of entry " .. entry .. " should appear")
	TargetUnit(guid)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(guid) end, 15000, "the creature dies"), "a creature of entry " .. entry .. " should die")
	if onCorpse then
		onCorpse(guid)
	end
	-- A corpse left here is still found by scenarios looking for this entry.
	GM.DestroyMonster(guid)
end

--- Uses the quest object `entry` near a spot with the generic Open spell.
function Book.Use(entry, spot, what)
	local guid
	Assert(WaitUntil(function() guid = FindNearestObjectByEntry(entry, spot[1], spot[2], spot[3]); return guid ~= nil end, 10000, what),
		"the " .. what .. " should be there")
	Assert(CastSpellOnObject(OPEN, guid), "using the " .. what .. " should be accepted")
	WaitUntil(function() return LastCastResult() == "ok" end, 9000, what .. " used")
	Assert(LastCastResult() == "ok", "the " .. what .. " should be usable, cast " .. LastCastResult())
	Sleep(500)
end

local function ClearRegister()
	for _, entry in ipairs(ABBEY_DEAD) do
		for _ = 1, 8 do
			local guid = FindNearestUnitByEntry(entry, GetPosX(Me()), GetPosY(Me()), GetPosZ(Me()))
			if not guid or GetDistance(Me(), guid) > 30 then
				break
			end
			TargetUnit(guid)
			GM.KillTarget()
			WaitUntil(function() return not IsAlive(guid) end, 10000, "hostile dies")
			Sleep(300)
		end
	end
end

--- Level 10, then 123 "A Place in the Choir" and 59 "Silence the Cantor": all that comes before the fourth book.
function Book.OpenTheLine()
	if GetLevel(Me()) < 10 then
		GM.LevelUp(10 - GetLevel(Me()))
		Assert(WaitUntil(function() return GetLevel(Me()) >= 10 end, 15000, "level 10"), "the character should reach level 10")
	end
	Book.Accept(Book.AtEdwin(), 123)
	for _, register in ipairs(REGISTERS) do
		Book.Port(register[2] - 1.5, register[3], register[4])
		ClearRegister()
		Book.Use(register[1], { register[2], register[3], register[4] }, "burial register")
	end
	local edwin = Book.AtEdwin()
	Book.HandIn(edwin, 123, 210)
	Book.Accept(edwin, 59)
	Book.ToField()
	Book.Slay(Book.VEYR)
	Book.HandIn(Book.AtEdwin(), 59, 3000)
end

--- 128 to 130. `collect()` runs at the starting field with 129 in the log and has to bring 10 wax and 5 iron.
function Book.ForgeKey(collect)
	Book.Accept(Book.AtEdwin(), 128)
	Book.ToField()
	for _, boss in ipairs({ Book.OSWIN, Book.MERETH, Book.VEYR }) do
		Book.Slay(boss)
	end
	local edwin = Book.AtEdwin()
	Book.HandIn(edwin, 128, 1200)

	Book.Accept(edwin, 129)
	Book.ToField()
	collect()
	local calloran = Book.AtCalloran()
	Book.HandIn(calloran, 129, 400)
	Assert(GetItemCount(Book.WAX) == 0 and GetItemCount(Book.IRON) == 0, "Calloran should keep wax and iron")

	Book.Accept(calloran, 130)
	Book.Port(STONE_SPOT[1] - 1.5, STONE_SPOT[2], STONE_SPOT[3] - 1.5)
	ClearHeardSounds()
	Book.Use(Book.STONE, STONE_SPOT, "middle stone")
	Assert(SoundCount(Book.STONE_SOUND) == 1, "the stone should answer the key once, heard " .. SoundCount(Book.STONE_SOUND))
	Book.HandIn(Book.AtEdwin(), 130, 300)
	Assert(WaitUntil(function() return GetItemCount(Book.KEY_RING) == 1 end, 10000, "key ring"), "Edwin should hand back the key ring")
end

--- The whole way for scenarios that only want the key.
function Book.EarnKey()
	Book.OpenTheLine()
	Book.ForgeKey(function()
		GM.AddItem(Book.WAX, 10)
		GM.AddItem(Book.IRON, 5)
		Assert(WaitUntil(function() return GetItemCount(Book.WAX) == 10 and GetItemCount(Book.IRON) == 5 end, 10000, "wax and iron"),
			"wax and iron should be in the backpack")
	end)
	Log("the key is earned")
end

return Book

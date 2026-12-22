-- e2e-timeout: 420
-- e2e-own-character: ags
--
-- The solo part of the Hollow Choir quest line at the abbey ruin, played by a level 9 character the way
-- a player does it: every quest is taken and handed in at its npc, see docs/world/bible.md, section 3.9.
--
--   * 122: breadcrumb from Gatewarden Rook to Edwin Ashcombe at the west arch.
--   * 123: the three registers in the cloister.
--   * 125 and 126, taken together: eight Oathbound Remains and the four grave lamps on the grounds.
--
-- A used lamp stays lit for a while and then goes out again for the next player. The scenario proves that by
-- abandoning 126 after three lamps and lighting all four from the start.
--
-- The dungeon quests behind them are covered by crypt_quest_chain.lua.

local me = Me()

local ROOK, EDWIN = 47, 221
local REMAINS, SENTINEL, CHORISTER = 222, 223, 224
local OPEN = 39
local LAMP_RESET_MS = 20000

local POS = {
	rook = { 101.5, 4.1, 500.5 },
	edwin = { 104.1, 29.5, 341.25 },
}
local REGISTERS = { { 48, 117.7, 29.6, 339.9 }, { 49, 120.7, 29.6, 350.1 }, { 50, 127.7, 29.6, 341.9 } }
local LAMPS = { { 52, 56.0, 2.1, 370.5 }, { 53, 93.0, 21.9, 368.0 }, { 54, 126.2, 28.5, 329.0 }, { 55, 147.5, 32.1, 359.5 } }
local GRAVES = {
	{ 50, 2.7, 361 }, { 78, 6.1, 348 }, { 80, 16.3, 368 }, { 177, 31.2, 306 }, { 65, 2.0, 319 }, { 50, 1.1, 328 },
	{ 122.5, 29.8, 365 }, { 139.5, 31.1, 332.5 }, { 154, 30.9, 331.2 }, { 169, 33.1, 362 }, { 112, 30.3, 371 },
}

local function Port(x, y, z)
	GM.Worldport(0, x, y + 0.6, z, 0)
	Sleep(1200)
end

local function Unit(entry, p, what)
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestUnitByEntry(entry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should stand at its place")
	return guid
end

local function Accept(npcEntry, p, questId, what)
	Port(p[1] + 2, p[2], p[3])
	AcceptQuestFrom(Unit(npcEntry, p, what), questId)
	Sleep(800)
end

-- The money is the proof that every credit arrived: an incomplete quest pays nothing.
local function HandIn(questId, copper)
	Port(POS.edwin[1] + 2, POS.edwin[2], POS.edwin[3])
	local before = GetMoney()
	TurnInQuestAt(Unit(EDWIN, POS.edwin, "Edwin Ashcombe"), questId, 0)
	Assert(WaitUntil(function() return GetMoney() ~= before end, 10000, "quest " .. questId .. " rewarded"),
		"quest " .. questId .. " should be complete and pay its reward at Edwin")
	Assert(GetMoney() == before + copper,
		"quest " .. questId .. " should pay " .. copper .. " copper, it paid " .. (GetMoney() - before))
	Log("Quest " .. questId .. " rewarded")
end

local remainsKilled = 0

--- Kills whatever walks the grounds near the character: Open cannot be cast in combat.
local function ClearField(radius)
	for _, entry in ipairs({ REMAINS, SENTINEL, CHORISTER }) do
		for _ = 1, 8 do
			local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
			if not guid or GetDistance(me, guid) > radius or not IsAlive(guid) then break end
			TargetUnit(guid)
			GM.KillTarget()
			Assert(WaitUntil(function() return not IsAlive(guid) end, 10000, "hostile dies"), "GM.KillTarget should kill it")
			if entry == REMAINS then remainsKilled = remainsKilled + 1 end
			Sleep(300)
		end
	end
end

local function UseObject(entry, x, y, z, what)
	Port(x - 1.5, y, z)
	ClearField(30)
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestObjectByEntry(entry, x, y, z)
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should be there for a player on the quest")
	for attempt = 1, 5 do
		Assert(CastSpellOnObject(OPEN, guid), "the Open cast on " .. what .. " should be accepted")
		local done = WaitUntil(function()
			local result = LastCastResult()
			return result == "ok" or string.sub(result, 1, 6) == "failed"
		end, 9000, what .. " used")
		if done and LastCastResult() == "ok" then
			Sleep(500)
			return
		end
		Log(what .. ": cast " .. tostring(LastCastResult()) .. ", clearing the field (attempt " .. attempt .. ")")
		ClearField(45)
		Sleep(2500)
	end
	Fail(what .. " should be usable (cast result " .. tostring(LastCastResult()) .. ")")
end

GM.LevelUp(9 - GetLevel(me))
Assert(WaitUntil(function() return GetLevel(me) == 9 end, 15000, "reaches level 9"), "the character should be level 9")
GM.Godmode(true)

-- 122 and 123 ---------------------------------------------------------------------------------------
Accept(ROOK, POS.rook, 122, "Gatewarden Elias Rook")
HandIn(122, 60)
Accept(EDWIN, POS.edwin, 123, "Edwin Ashcombe")
for _, r in ipairs(REGISTERS) do
	UseObject(r[1], r[2], r[3], r[4], "register " .. r[1])
end
HandIn(123, 210)

-- 125 and 126 together --------------------------------------------------------------------------------
Accept(EDWIN, POS.edwin, 125, "Edwin Ashcombe")
Accept(EDWIN, POS.edwin, 126, "Edwin Ashcombe")
remainsKilled = 0
for index = 1, 3 do
	local lamp = LAMPS[index]
	UseObject(lamp[1], lamp[2], lamp[3], lamp[4], "lamp " .. lamp[1])
end

AbandonQuest(126)
Sleep(800)
Accept(EDWIN, POS.edwin, 126, "Edwin Ashcombe")
Sleep(LAMP_RESET_MS)
for _, lamp in ipairs(LAMPS) do
	UseObject(lamp[1], lamp[2], lamp[3], lamp[4], "lamp " .. lamp[1])
end
HandIn(126, 210)

for _, grave in ipairs(GRAVES) do
	if remainsKilled >= 8 then break end
	Port(grave[1] + 3, grave[2], grave[3])
	ClearField(20)
end
Assert(remainsKilled >= 8, "the grounds should hold eight Oathbound Remains, killed " .. remainsKilled)
HandIn(125, 230)

GM.Godmode(false)
Assert(not IsDisconnected(), "world server should still be alive")

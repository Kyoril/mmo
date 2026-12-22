-- e2e-own-character: cqc
-- e2e-timeout: 420
--
-- The dungeon part of the Hollow Choir quest line, given and ended by Edwin Ashcombe at the abbey ruin:
-- 123 opens 124 "Brother Oswin", 134 "Sister Mereth" and 59 "Silence the Cantor", which are taken together for
-- one run through the crypt. 59 opens the dailies 60 to 62.
--
-- Osric's sheet with the tune makes a small line of its own: 53 opens 133, which brings the sheet to Edwin, and 127
-- takes it back. 127 needs both 133 and 59, so a character who came through Gatewarden Rook is not offered it.
--
-- This is what actually points a capped character at the dungeon, so it needs to be more than a proto
-- round-trip: the prerequisites come from prevquestid back-links, the objectives name creatures that only
-- exist on map 1, and the capstone offers a reward choice.
--
-- 57 and 58 have no giver any more. A character who still carries them finishes them at Osric.
--
-- Targets are spawned with GM.CreateMonster rather than hunted down in the crypt: GM.KillTarget tags what it
-- kills, so a spawned creature grants real kill credit.

local me = Me()

local EDWIN, OSRIC = 221, 64
local REMAINS, SENTINEL, CHORISTER = 222, 223, 224
local GRAVEWARDEN, OSWIN, MERETH, VEYR = 92, 86, 87, 88
local MORTHAS = 61
local SASH, BRACERS, GLOVES = 153, 154, 277
local BELL_SOUND, OPEN = 263, 39

local POS = {
	edwin = { 104.1, 29.5, 341.25 },
	osric = { -436.0, -0.9, 262.0 },
}
local REGISTERS = { { 48, 117.7, 29.6, 339.9 }, { 49, 120.7, 29.6, 350.1 }, { 50, 127.7, 29.6, 341.9 } }

-- Where the character starts. Guards and quest givers attack a spawned creature at once, and a kill counts only
-- for whoever hit it first: nothing may be spawned next to Edwin or in Osric's camp.
local KILLING_GROUND = { GetPosX(me), GetPosY(me) - 0.6, GetPosZ(me) }

local function Port(x, y, z)
	GM.Worldport(0, x, y + 0.6, z, 0)
	Sleep(1200)
end

local function At(npcEntry, p, what)
	Port(p[1] + 2, p[2], p[3])
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestUnitByEntry(npcEntry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should stand at its place")
	return guid
end

local function AtEdwin() return At(EDWIN, POS.edwin, "Edwin Ashcombe") end
local function AtOsric() return At(OSRIC, POS.osric, "Osric Dawnmere") end

local function Accept(npc, questId)
	AcceptQuestFrom(npc, questId)
	Sleep(800)
end

--- Turns `questId` in at `npc` and proves it paid exactly `copper`: an incomplete quest pays nothing.
local function HandIn(npc, questId, copper, rewardChoice)
	local before = GetMoney()
	TurnInQuestAt(npc, questId, rewardChoice or 0)
	Assert(WaitUntil(function() return GetMoney() ~= before end, 15000, "quest " .. questId .. " pays out"),
		"quest " .. questId .. " should be complete and pay " .. copper .. " copper")
	Assert(GetMoney() == before + copper,
		"quest " .. questId .. " should pay " .. copper .. " copper, it paid " .. (GetMoney() - before))
	Log("Quest " .. questId .. " turned in")
end

--- Spawns `count` of `entry` and kills each, granting quest credit.
local function KillFor(entry, count, label)
	Port(KILLING_GROUND[1], KILLING_GROUND[2], KILLING_GROUND[3])
	for i = 1, count do
		local g = GM.CreateMonster(entry)
		Assert(g ~= nil, label .. ": spawn " .. i .. " should exist")
		TargetUnit(g)
		GM.KillTarget()
		Assert(WaitUntil(function() return not IsAlive(g) end, 15000, label .. " " .. i .. " dies"),
			label .. ": kill " .. i .. " should register")

		-- Clear the corpse once the kill has been credited. Map 0's world instance is shared
		-- between scenarios, and a boss corpse left lying here is still an object of that entry:
		-- a later scenario doing FindUnitByEntry can latch onto it instead of the live boss on
		-- map 1, and then reads its health as 0 forever.
		GM.DestroyMonster(g)
	end
	Log(string.format("%s: %d killed", label, count))
end

local function ClearField()
	for _, entry in ipairs({ REMAINS, SENTINEL, CHORISTER }) do
		for _ = 1, 8 do
			local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
			if not guid or GetDistance(me, guid) > 30 or not IsAlive(guid) then break end
			TargetUnit(guid)
			GM.KillTarget()
			WaitUntil(function() return not IsAlive(guid) end, 10000, "hostile dies")
			Sleep(300)
		end
	end
end

local function ReadRegister(entry, x, y, z)
	Port(x - 1.5, y, z)
	ClearField()
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestObjectByEntry(entry, x, y, z)
		return guid ~= nil
	end, 10000, "register in view"), "register " .. entry .. " should be there for a player on the quest")
	Assert(CastSpellOnObject(OPEN, guid), "the Open cast should be accepted")
	WaitUntil(function() return LastCastResult() == "ok" end, 9000, "register read")
	Assert(LastCastResult() == "ok", "register " .. entry .. " should be readable, cast " .. LastCastResult())
	Sleep(500)
end

GM.Godmode(true)
GM.LevelUp(9)
Assert(WaitUntil(function() return GetLevel(me) >= 10 end, 15000, "reaches the level cap"),
	"the character must be level 10 before the dungeon quests can be accepted")

-- Midday: the abbey's own late bell only strikes in the evening and would spoil the count below.
GM.SetTimeOfDay("12:30", 1)

-- === 123 opens the dungeon quests ===
Accept(AtEdwin(), 123)
for _, r in ipairs(REGISTERS) do
	ReadRegister(r[1], r[2], r[3], r[4])
end
local edwin = AtEdwin()
HandIn(edwin, 123, 210)

-- === The dailies stay closed until the Cantor is silenced ===
Accept(edwin, 62)
KillFor(GRAVEWARDEN, 8, "Gravewarden")
edwin = AtEdwin()
local beforeDaily = GetMoney()
TurnInQuestAt(edwin, 62, 0)
Sleep(4000)
Assert(GetMoney() == beforeDaily, "daily 62 must not be available before quest 59 is done")
Log("Daily 62 refused before quest 59")

-- === One run for 124, 134 and 59 ===
Accept(edwin, 124)
Accept(edwin, 134)
Accept(edwin, 59)
KillFor(OSWIN, 1, "Brother Oswin")
KillFor(MERETH, 1, "Sister Mereth")
KillFor(VEYR, 1, "Cantor Veyr")
GM.ClearInventory()

edwin = AtEdwin()
HandIn(edwin, 124, 720)
HandIn(edwin, 134, 1000)

-- The capstone offers three rewards. Take the last one and check that it alone arrives. The bell strikes
-- once for Veyr, then Edwin speaks.
ClearHeardSounds()
local saysBefore = GetSayCount(edwin)
HandIn(edwin, 59, 3000, 2)
Assert(WaitUntil(function() return GetItemCount(GLOVES) == 1 end, 15000, "chosen reward arrives"),
	"choosing index 2 should grant the Sexton's Gloves")
Assert(GetItemCount(SASH) == 0 and GetItemCount(BRACERS) == 0, "the rewards not chosen must stay away")
Assert(WaitUntil(function() return GetSayCount(edwin) > saysBefore end, 12000, "Edwin speaks"),
	"Edwin should answer the bell")
Assert(GetLastSay(edwin) == "Once. That was for him.", "Edwin said: " .. tostring(GetLastSay(edwin)))
Sleep(4500)
Assert(SoundCount(BELL_SOUND) == 1, "the bell should strike once for Veyr, heard " .. SoundCount(BELL_SOUND))
Log("Edwin and the bell answered")
GM.ResetTimeOfDay(1)

-- === The dailies are open now ===
Accept(edwin, 60)
Accept(edwin, 61)
-- This character came without Osric's sheet, so there is nothing to take back yet.
Accept(edwin, 127)
KillFor(VEYR, 1, "Cantor Veyr")
KillFor(OSWIN, 1, "Brother Oswin")
KillFor(MERETH, 1, "Sister Mereth")
edwin = AtEdwin()
HandIn(edwin, 60, 2500)
HandIn(edwin, 61, 1800)
local osric = AtOsric()
local beforeMessage = GetMoney()
TurnInQuestAt(osric, 127, 0)
Sleep(4000)
Assert(GetMoney() == beforeMessage, "127 must not be offered to a character who never brought the tune (133)")
Log("Message 127 refused without the tune")

-- === The tune: 53 opens 133 at Osric, Edwin takes the sheet and sends it back with 127 ===
-- 49 and 50 only stand before 53, their own way through the barrows is covered by quest_path_1_to_10.lua.
for _, step in ipairs({ { 49, 58, "Barrowfield dead" }, { 50, 59, "Bones That Walk" } }) do
	GM.AcceptQuest(step[1])
	KillFor(step[2], 10, step[3])
	GM.TurnInQuest(step[1], 0)
	Sleep(800)
end
GM.AcceptQuest(53)
KillFor(MORTHAS, 1, "Barrow-King Morthas")
osric = AtOsric()
HandIn(osric, 53, 500)
Accept(osric, 133)
edwin = AtEdwin()
HandIn(edwin, 133, 60)
Accept(edwin, 127)
HandIn(AtOsric(), 127, 100)

-- === A character who still carries 57 and 58 finishes them at Osric ===
GM.AcceptQuest(57)
KillFor(GRAVEWARDEN, 6, "Gravewarden")
HandIn(AtOsric(), 57, 800)
GM.AcceptQuest(58)
KillFor(OSWIN, 1, "Brother Oswin")
KillFor(MERETH, 1, "Sister Mereth")
HandIn(AtOsric(), 58, 1500)

GM.Godmode(false)
Assert(not IsDisconnected(), "world server should still be alive")

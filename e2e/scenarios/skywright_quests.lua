-- e2e-timeout: 900
-- e2e-own-character: sky
--
-- The Skywright questline (95-99): Master Elowen Marsh on Gate Island in Haven gives the player
-- Dash and the first glider and teaches gliding and updrafts. See docs/skywright-quests.md.
--
-- Every quest is taken and handed in at its npc, the way a player does it:
--
--   * Wings over the Basin (95): breadcrumb from Watch-Captain Corwin Ashby to Elowen.
--   * Ash and Sailcloth (96): object-use credit on six stave piles in the River Valley, and a
--     gossip option at Bram Tollen that grants the exploration credit.
--   * The Stolen Folio (97): quest loot from Bosun Kerrick; rewards Dash and Elowen's Prototype.
--   * First Flight (98): equip the prototype, ride the launch thermal on Gate Island and glide west
--     through three ribbon area triggers (kill credit on three never-spawned units).
--   * On Warm Air (99): ride the updraft before Haven Keep onto the roof and raise the flag.

local me = Me()

local ASHBY, ELOWEN, BRAM, BOSUN = 98, 151, 152, 141
local STAVE_PILE, FLAG = 24, 25
local FOLIO, PROTOTYPE, KEEPSAKE = 184, 181, 185
local DASH = 1437
local MENU_BRAM = 33
local OPEN = 39

local POS = {
	ashby = { -680.5, 0.2, 963.0 },
	elowen = { -662.0, 0.2, 890.0 },
	bram = { -705.0, 0.36, 895.0 },
	bosun = { -484.0, 0.5, 782.0 },
	thermal = { -683.0, 1.7, 880.0 },
	keepColumn = { -689.0, 2.6, 1043.0 },
	flag = { -689.0, 24.1, 1070.0 },
	staves = { { -533, 5.16, 650 }, { -509, 0.98, 705 }, { -534, 0.77, 698 }, { -551, 2.64, 680 }, { -558, 5.38, 656 }, { -534, 7.38, 614 } },
}

-- The three ribbons of First Flight: area trigger id, box centre and full size (docs/skywright-quests.md).
local RIBBONS = {
	{ id = 14, c = { -700, 22.5, 880 }, s = { 12, 17, 20 } },
	{ id = 15, c = { -725, 16.5, 880 }, s = { 12, 17, 20 } },
	{ id = 16, c = { -750, 11.0, 880 }, s = { 12, 16, 20 } },
}

local function Port(p, dx, dz)
	GM.Worldport(0, p[1] + (dx or 0), p[2] + 0.6, p[3] + (dz or 0), 0)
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

local function Object(entry, p, what)
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestObjectByEntry(entry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should be there for a player on the quest")
	return guid
end

local function Snapshot()
	return { xp = GetXp(), money = GetMoney(), level = GetLevel(me) }
end

local function Changed(s)
	return GetXp() ~= s.xp or GetMoney() ~= s.money or GetLevel(me) ~= s.level
end

local function Accept(npcEntry, p, questId, what)
	Port(p, 2, 0)
	AcceptQuestFrom(Unit(npcEntry, p, what), questId)
	Sleep(800)
end

-- The reward is the proof that every credit arrived: an incomplete quest pays nothing.
local function HandIn(npcEntry, p, questId, what)
	Port(p, 2, 0)
	local s = Snapshot()
	TurnInQuestAt(Unit(npcEntry, p, what), questId, 0)
	Assert(WaitUntil(function() return Changed(s) end, 10000, "quest " .. questId .. " rewarded"),
		"quest " .. questId .. " should be complete and pay its reward at " .. what)
	Log("Quest " .. questId .. " rewarded")
end

-- Valley wolves and the Thornhand men roam near the objectives; Open cannot be cast in combat.
local HOSTILES = { 142, 140, 141 }

local function ClearField()
	for _, entry in ipairs(HOSTILES) do
		for _ = 1, 10 do
			local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
			if not guid or GetDistance(me, guid) > 45 or not IsAlive(guid) then break end
			TargetUnit(guid)
			GM.KillTarget()
			WaitUntil(function() return not IsAlive(guid) end, 10000, "hostile dies")
			Sleep(300)
		end
	end
end

local function UseObject(guid, what)
	for attempt = 1, 5 do
		Assert(CastSpellOnObject(OPEN, guid), "the Open cast on " .. what .. " should be accepted")
		local done = WaitUntil(function()
			local result = LastCastResult()
			return result == "ok" or string.sub(result, 1, 6) == "failed"
		end, 9000, what .. " used")
		if done and LastCastResult() == "ok" then
			return
		end
		Log(what .. ": cast " .. tostring(LastCastResult()) .. ", clearing the field (attempt " .. attempt .. ")")
		ClearField()
		Sleep(2500)
	end
	Fail(what .. " should be usable (cast result " .. tostring(LastCastResult()) .. ")")
end

-- The server checks an area trigger against the last position the client sent, which trails the
-- bot by up to one heartbeat (250 ms, 2.5 m at glide speed): report a ribbon only well inside it.
local function Inside(r)
	return math.abs(GetPosX(me) - r.c[1]) <= r.s[1] / 2 - 3
		and math.abs(GetPosY(me) - r.c[2]) <= r.s[2] / 2
		and math.abs(GetPosZ(me) - r.c[3]) <= r.s[3] / 2
end

-- ------------------------------------------------------------------------------------------------
-- Setup: level 10, unkillable, daylight.
-- ------------------------------------------------------------------------------------------------
if GetLevel(me) < 10 then
	GM.LevelUp(10 - GetLevel(me))
end
GM.Godmode(true)
GM.SetTimeOfDay("12:00", 1)

-- 95 Wings over the Basin ---------------------------------------------------------------------------
Accept(ASHBY, POS.ashby, 95, "Watch-Captain Corwin Ashby")
HandIn(ELOWEN, POS.elowen, 95, "Master Elowen Marsh")

-- 96 Ash and Sailcloth -----------------------------------------------------------------------------
Accept(ELOWEN, POS.elowen, 96, "Master Elowen Marsh")
for index, p in ipairs(POS.staves) do
	Port(p, 1.5, 0)
	UseObject(Object(STAVE_PILE, p, "stave pile " .. index), "stave pile " .. index)
	Sleep(500)
end
Port(POS.bram, 2, 0)
SelectGossipOption(Unit(BRAM, POS.bram, "Bram Tollen"), MENU_BRAM, 1)
Sleep(1500)
HandIn(ELOWEN, POS.elowen, 96, "Master Elowen Marsh")

-- 97 The Stolen Folio ------------------------------------------------------------------------------
Accept(ELOWEN, POS.elowen, 97, "Master Elowen Marsh")
Port(POS.bosun, -4, 0)
local bosun = Unit(BOSUN, POS.bosun, "Bosun Kerrick")
TargetUnit(bosun)
GM.KillTarget()
Assert(WaitUntil(function() return not IsAlive(bosun) end, 10000, "bosun dies"), "GM.KillTarget should kill the bosun")
GM.Worldport(0, GetPosX(bosun) + 1.5, GetPosY(bosun) + 0.6, GetPosZ(bosun), 0)
Sleep(1200)
LootUnit(bosun)
Sleep(800)
for slot = 0, 3 do
	TakeLootItem(slot)
end
Assert(WaitUntil(function() return GetItemCount(FOLIO) >= 1 end, 8000, "folio looted"), "the bosun should carry Elowen's Folio")
ReleaseLoot(bosun)
HandIn(ELOWEN, POS.elowen, 97, "Master Elowen Marsh")
Assert(WaitUntil(function() return HasSpell(DASH) end, 5000, "Dash learned"), "The Stolen Folio should teach Dash")
Assert(WaitUntil(function() return GetItemCount(PROTOTYPE) == 1 end, 5000, "prototype received"),
	"The Stolen Folio should give Elowen's Prototype")

-- 98 First Flight ----------------------------------------------------------------------------------
Accept(ELOWEN, POS.elowen, 98, "Master Elowen Marsh")
EquipFromBackpack()
Assert(WaitUntil(function() return GetMaxVigor() > 0 end, 10000, "glider equipped"), "equipping the prototype should grant Vigor")
Assert(WaitUntil(function() return GetVigor() >= GetMaxVigor() end, 30000, "Vigor full"), "Vigor should be full before the flight")

Port(POS.thermal)
SetLandingHeight(0.0)
Assert(Jump(), "the bot should jump into the thermal")
Sleep(300)
Assert(OpenGlider(), "the glider should open in the thermal")
SetGlideDirection(0, 0)
Assert(WaitUntil(function() return GetPosY(me) >= 25 end, 10000, "carried up"),
	"the launch thermal should carry the glider up, it is at " .. string.format("%.1f", GetPosY(me)))
Log(string.format("thermal top reached at %.1f", GetPosY(me)))
SetGlideDirection(-1, 0)
for index, ribbon in ipairs(RIBBONS) do
	Assert(WaitUntil(function() return Inside(ribbon) end, 10000, "ribbon " .. index),
		string.format("the glide should pass ribbon %d (at %.1f, %.1f, %.1f)", index, GetPosX(me), GetPosY(me), GetPosZ(me)))
	SendAreaTrigger(ribbon.id)
	Log(string.format("ribbon %d at %.1f / %.1f / %.1f", index, GetPosX(me), GetPosY(me), GetPosZ(me)))
end
Assert(WaitUntilLanded(30), "the glider should come down")
Sleep(1000)
HandIn(ELOWEN, POS.elowen, 98, "Master Elowen Marsh")

-- 99 On Warm Air -----------------------------------------------------------------------------------
Accept(ELOWEN, POS.elowen, 99, "Master Elowen Marsh")
Assert(WaitUntil(function() return GetVigor() >= GetMaxVigor() end, 30000, "Vigor full"), "Vigor should be full before the climb")
Port(POS.keepColumn)
SetLandingHeight(POS.flag[2])
Assert(Jump(), "the bot should jump into the Keep column")
Sleep(300)
Assert(OpenGlider(), "the glider should open in the Keep column")
SetGlideDirection(0, 0)
Assert(WaitUntil(function() return GetPosY(me) >= 30 end, 10000, "above the roof"),
	"the Keep column should carry the glider above the roof, it is at " .. string.format("%.1f", GetPosY(me)))
SetGlideDirection(0, 1)
-- Over the flag, let go: without input the glider brakes and sinks onto the roof.
Assert(WaitUntil(function() return GetPosZ(me) >= POS.flag[3] - 4 end, 10000, "over the flag"),
	"the glider should reach the roof above the flag")
SetGlideDirection(0, 0)
Assert(WaitUntilLanded(20), "the glider should land on the Keep roof")
Log(string.format("landed on the roof at %.1f / %.1f / %.1f", GetPosX(me), GetPosY(me), GetPosZ(me)))
Assert(GetPosZ(me) > 1058 and GetPosZ(me) < 1094, "the glider should come down over the Keep roof")
Assert(MoveTo(POS.flag[1] + 1.5, POS.flag[2], POS.flag[3], 15000), "the bot should walk to the flag on the roof")
UseObject(Object(FLAG, POS.flag, "the Skywright Flag"), "the Skywright Flag")
Sleep(500)
HandIn(ELOWEN, POS.elowen, 99, "Master Elowen Marsh")
Assert(WaitUntil(function() return GetItemCount(KEEPSAKE) >= 1 end, 5000, "keepsake received"),
	"On Warm Air should give the Skywright's Gull Feather")

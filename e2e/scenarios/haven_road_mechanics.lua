-- e2e-timeout: 300
-- e2e-own-character: hvr
--
-- The trigger actions the open-world quests are built from, run by a real world server (no unit test
-- can execute a trigger). Three Haven Road quests cover them; the wiring of the others is checked by
-- tools/tests/test_haven_road_data.py, and e2e/playtests/haven_road_quests.lua plays all of them.
--
--   * 79: a gossip option turns a friendly npc and his thugs hostile (SetFaction).
--   * 82: a quest item makes creatures follow, an area trigger hands them in (DeliverFollowers).
--   * 83: an object use starts waves that end in a named creature with quest loot.

local me = Me()

local PETRA, BRASK, THUG, ODELL, HESPER, SOW = 125, 129, 130, 132, 133, 134
local DUSKLING, HARROW, WATCHFIRE = 135, 136, 17
local TURNIPS, TOKEN = 164, 165
local MENU_BRASK, AT_PEN = 23, 9

local POS = {
	petra = { -571.0, 10.72, 452.0 },
	brask = { -434.0, 2.32, 362.5 },
	odell = { -711.0, 28.29, 547.0 },
	hesper = { -712.0, 26.71, 562.0 },
	sows = { { -778.31, 27.19, 552.67 }, { -792.41, 28.95, 544.7 }, { -780.22, 28.61, 533.38 }, { -780.29, 30.0, 513.19 }, { -757.08, 29.0, 516.58 }, { -790.29, 31.77, 500.53 } },
	watchfire = { -757.0, 24.19, 584.0 },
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

-- A quest counts as done when the realm pays out for it: GM.TurnInQuest only works on a quest whose
-- objectives are complete, so the reward is the proof that every credit arrived.
local function Snapshot()
	return { xp = GetXp(), money = GetMoney(), level = GetLevel(me) }
end

local function Changed(s)
	return GetXp() ~= s.xp or GetMoney() ~= s.money or GetLevel(me) ~= s.level
end

local function ExpectRewarded(questId, choice, what)
	local s = Snapshot()
	GM.TurnInQuest(questId, choice or 0)
	Assert(WaitUntil(function() return Changed(s) end, 10000, what .. " rewarded"),
		"quest " .. questId .. " (" .. what .. ") should be complete and pay its reward")
	Log("Quest " .. questId .. " rewarded: " .. what)
end

local function Kill(guid)
	TargetUnit(guid)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(guid) end, 10000, "target dies"), "GM.KillTarget should kill the target")
end

-- World objects are used through the generic Open spell (a 5 s cast), as the game client does it.
local OPEN = 39

-- How many of Brask's two thugs are after us. Each is looked up by its own place at the bridge.
local THUG_PLACES = { { -427.5, 1.24, 357.5 }, { -431.0, 1.32, 368.5 } }
local function FindThugs()
	local thugs = {}
	for _, place in ipairs(THUG_PLACES) do
		thugs[#thugs + 1] = FindNearestUnitByEntry(THUG, place[1], place[2], place[3])
	end
	return thugs
end

local function CountAttackers(units)
	local count = 0
	for _, guid in ipairs(units) do
		if GetTarget(guid) == me then count = count + 1 end
	end
	return count
end

local function KillAll(entry, range)
	for _ = 1, 10 do
		local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
		if not guid or (range and GetDistance(me, guid) > range) then return end
		Kill(guid)
		Sleep(300)
	end
end

-- Everything hostile the Haven Road content puts into the open world.
local HOSTILES = { DUSKLING, 137, 142, 140, 141, 146 }

-- Kills what stands close enough to pull the character into combat, as a player would have to.
local function ClearField()
	for _, entry in ipairs(HOSTILES) do
		KillAll(entry, 45)
	end
end

local function UseObject(guid, what)
	-- Open cannot be cast in combat. Whatever a lure woke has to be dealt with first, as a player
	-- would, so a refused cast kills what is around and tries again.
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

local function TakeLoot(guid, itemId, count, what, isObject)
	local before = GetItemCount(itemId)
	if isObject then
		-- opening a chest leaves its loot window open
		UseObject(guid, what)
	else
		-- a corpse is looted from next to it
		GM.Worldport(0, GetPosX(guid) + 1.5, GetPosY(guid) + 0.6, GetPosZ(guid), 0)
		Sleep(1200)
		LootUnit(guid)
	end
	Sleep(800)
	for slot = 0, 3 do
		TakeLootItem(slot)
	end
	Assert(WaitUntil(function() return GetItemCount(itemId) >= before + count end, 8000, what),
		what .. " should be lootable (have " .. tostring(GetItemCount(itemId)) .. ")")
	ReleaseLoot(guid)
	Sleep(300)
end

GM.LevelUp(9 - GetLevel(me))
GM.Godmode(true)
GM.SetTimeOfDay("12:00", 1)

-- 79 follows on 78, which has no objective.
GM.AcceptQuest(78)
ExpectRewarded(78, 0, "Beyond the Old Stone Bridge")

-- ------------------------------------------------------------------------------------------------
-- 79 The King's Toll: gossip option -> hostile npc.
-- ------------------------------------------------------------------------------------------------
Port(POS.brask, -4, 0)
local brask = Unit(BRASK, POS.brask, "Tollmaster Brask")

-- Without the quest the option is not offered, so picking it does nothing.
SelectGossipOption(brask, MENU_BRASK, 1)
Sleep(2000)
Assert(CountUnitsByEntry(THUG) == 2, "Brask's two thugs should stand by him all the time")
Assert(CountAttackers(FindThugs()) == 0, "Brask's thugs must stay peaceful towards a player who is not on the quest")
Assert(GetTarget(brask) ~= me, "Brask must stay peaceful towards a player who is not on the quest")

Port(POS.petra, 2, 0)
local petra = Unit(PETRA, POS.petra, "Road-Warden Petra Lowell")
AcceptQuestFrom(petra, 79)
Sleep(1000)

Port(POS.brask, -4, 0)
brask = Unit(BRASK, POS.brask, "Tollmaster Brask")
local thugs = FindThugs()
Assert(#thugs == 2 and thugs[1] ~= thugs[2], "both thugs should stand at the bridge")
SelectGossipOption(brask, MENU_BRASK, 1)
-- They used to appear out of nowhere and then stand around for six seconds.
Assert(WaitUntil(function() return CountAttackers(thugs) == 2 end, 4000, "thugs attack"),
	"Brask's two thugs should attack the player who refused the toll right away")
Assert(WaitUntil(function() return GetTarget(brask) == me end, 10000, "Brask attacks"),
	"Brask should turn hostile and attack the player who refused the toll")
Kill(brask)
KillAll(THUG)
ExpectRewarded(79, 0, "The King's Toll")

-- ------------------------------------------------------------------------------------------------
-- 82 Pigs in the Corn: turnip -> follow -> pen.
-- ------------------------------------------------------------------------------------------------
Port(POS.hesper, 2, 0)
local hesper = Unit(HESPER, POS.hesper, "Goodwife Hesper Wainbrook")
AcceptQuestFrom(hesper, 82)
Assert(WaitUntil(function() return GetItemCount(TURNIPS) >= 1 end, 8000, "turnips handed over"),
	"accepting the quest should hand over the Wainbrook Turnips")

-- Walking into the pen without sows gives nothing.
SendAreaTrigger(AT_PEN)
Sleep(1000)

-- Walk from sow to sow (no teleports: the ones already following have to keep up).
Port(POS.sows[1], 4, 0)
SendAreaTriggerLeft(AT_PEN)
local lured = {}
local luredCount = 0
for _, spot in ipairs(POS.sows) do
	if luredCount >= 4 then break end

	Assert(MoveTo(spot[1] - 4, spot[2], spot[3], 60000), "should be able to walk through the corn")
	-- The sows wander, so one that already follows us can be closer to the spot than the one we came for.
	local sow = FindNearestUnitByEntry(SOW, spot[1], spot[2], spot[3], lured)
	if sow and GetDistance(me, sow) < 22 then
		TargetUnit(sow)
		Assert(UseItem(TURNIPS, sow), "the turnips should be in the backpack")
		if WaitUntil(function() return GetDistance(me, sow) < 6 end, 15000, "sow follows") then
			lured[sow] = true
			luredCount = luredCount + 1
			Log("Sow " .. luredCount .. " follows")
		end
		-- the turnip spell has a short cooldown
		Sleep(1700)
	end
end
Assert(luredCount >= 4, "four sows should follow the turnips (got " .. luredCount .. ")")

Assert(MoveTo(POS.hesper[1] + 2, POS.hesper[2], POS.hesper[3], 120000), "should be able to walk the sows back to the farm")
-- let the herd catch up
local function HerdIsHere()
	for sow in pairs(lured) do
		if GetDistance(me, sow) > 9 then return false end
	end
	return true
end
if not WaitUntil(HerdIsHere, 45000, "the herd arrives") then
	for sow in pairs(lured) do
		Log("sow " .. sow .. " is " .. tostring(GetDistance(me, sow)) .. " m away, alive " .. tostring(IsAlive(sow)))
	end
	Fail("the four sows should follow the player back to the farm")
end
-- what the client shows runs a little ahead of where the server has them
Sleep(4000)
SendAreaTrigger(AT_PEN)
Sleep(2500)
ExpectRewarded(82, 0, "Pigs in the Corn")

-- ------------------------------------------------------------------------------------------------
-- 83 The Scarecrow Watch, 84 A Token in the Ashes: wave event, loot starts a quest.
-- ------------------------------------------------------------------------------------------------
Port(POS.odell, 2, 0)
local odell = Unit(ODELL, POS.odell, "Farmer Odell Wainbrook")
AcceptQuestFrom(odell, 83)
Sleep(1000)

Port(POS.watchfire, 2, 0)
Assert(CountUnitsByEntry(DUSKLING) == 0, "no dusklings in the fields by day")
UseObject(Object(WATCHFIRE, POS.watchfire, "the field watch-fire"), "the field watch-fire")
Assert(WaitUntil(function() return CountUnitsByEntry(DUSKLING) >= 2 end, 10000, "first wave"),
	"lighting the watch-fire should draw the first dusklings")
local harrow
Assert(WaitUntil(function()
	harrow = FindUnitByEntry(HARROW)
	return harrow ~= nil
end, 60000, "Harrow rises"), "Harrow, the Field-Haunt should rise after the waves")
Kill(harrow)
TakeLoot(harrow, TOKEN, 1, "the Scorched Thorn Token")
KillAll(DUSKLING)
ExpectRewarded(83, 0, "The Scarecrow Watch")

GM.ResetTimeOfDay(1)
GM.Godmode(false)
Log("Haven Road mechanics ok")

-- e2e-timeout: 150
-- e2e-own-character: esc
--
-- An escort that ends early sends its npc home, so the next player finds him at his place: once
-- abandoned on the trail, once with the escorting player gone from the world. The disconnect needs
-- real servers. The quest itself (112) is held by tools/tests/test_valley_south_data.py and played by
-- e2e/playtests/valley_south_path.lua.

local me = Me()

local BERRIN, THIEF, WOLF = 203, 211, 209
local TIMBER, ARMBAND = 40, 250
local POS = {
	berrin = { -226.0, 19.4, 757.0 },
	timber = { -268.0, 16.52, 815.0 },
}
local HOSTILES = { THIEF, WOLF }

local function Port(p, dx, dz)
	GM.Worldport(0, p[1] + (dx or 0), p[2] + 0.6, p[3] + (dz or 0), 0)
	Sleep(1200)
end

local function Unit(entry, p, what)
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestUnitByEntry(entry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should stand at their place")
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

local function Kill(guid)
	TargetUnit(guid)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(guid) end, 10000, "target dies"), "GM.KillTarget should kill the target")
end

local function KillAll(entry, range)
	for _ = 1, 12 do
		local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
		if not guid or (range and GetDistance(me, guid) > range) then return end
		Kill(guid)
		Sleep(300)
	end
end

local function ClearField()
	for _, entry in ipairs(HOSTILES) do
		KillAll(entry, 40)
	end
end

-- World objects are used through the generic Open spell (a 5 s cast), as the game client does it.
local OPEN = 39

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

local function UseAt(entry, p, what)
	Port(p, 1.5, 0)
	ClearField()
	UseObject(Object(entry, p, what), what)
	Sleep(400)
end

GM.LevelUp(5 - GetLevel(me))
GM.Godmode(true)

-- The escort follows on 110, which has no objective, and 111: an armband and the stolen timber pile.
GM.AcceptQuest(110)
GM.TurnInQuest(110)
GM.AcceptQuest(111)
GM.AddItem(ARMBAND, 1)
UseAt(TIMBER, POS.timber, "the stolen timber pile")
GM.TurnInQuest(111)

Port(POS.berrin, 2, 0)
local berrin = Unit(BERRIN, POS.berrin, "Berrin Fennick")

-- An escort that ends early sends Berrin home, so the next player finds him at his place: once
-- abandoned on the trail, once with the escorting player gone from the world.
local function NearHome(guid)
	local dx, dz = GetPosX(guid) - POS.berrin[1], GetPosZ(guid) - POS.berrin[3]
	return dx * dx + dz * dz < 16
end
local function DragBerrin()
	AcceptQuestFrom(berrin, 112)
	Sleep(1000)
	-- along the cart road, short of the ambush and away from the thieves' camp he would fight
	MoveTo(-206.0, 18.5, 742.0, 20000)
	Assert(WaitUntil(function() return not NearHome(berrin) end, 20000, "Berrin sets out"), "Berrin should follow on accept")
	Sleep(2000)
end
DragBerrin()
AbandonQuest(112)
Assert(WaitUntil(function() return NearHome(berrin) end, 40000, "Berrin home after abandon"),
	"Berrin should walk home when the escort is abandoned")
Port(POS.berrin, 2, 0)
berrin = Unit(BERRIN, POS.berrin, "Berrin Fennick")
DragBerrin()
ExpectDisconnect()
Assert(LoginElsewhere(15000), "second login should be accepted")
Assert(WaitUntil(function() return IsDisconnected() end, 15000, "session displaced"), "first session should be kicked")
Assert(Reconnect(30000), "reconnect")
me = Me()
AbandonQuest(112)
Port(POS.berrin, 2, 0)
berrin = Unit(BERRIN, POS.berrin, "Berrin Fennick")
Assert(WaitUntil(function() return NearHome(berrin) end, 40000, "Berrin home after the escort left"),
	"Berrin should walk home when the escorting player leaves the world")

GM.Godmode(false)
Log("the escort went home both times")

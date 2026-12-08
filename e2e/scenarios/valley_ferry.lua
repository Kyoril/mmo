-- e2e-timeout: 300
-- e2e-own-character: fer
--
-- Old Tam's ferry on the valley's south path (docs/superpowers/specs/2026-12-08-falwyn-valley-concept-design.md,
-- section 6): a gossip option at either landing carries the player across the river.
--
--   * East -> west and west -> east, each through the ferryman's gossip option.
--   * A player in combat is not carried across, and the ferry hand says why.
--   * The first crossing plays the river camera flight.
--   * A player who loses the connection right after the crossing stands on the far bank.

local me = Me()

local JORY, TAM = 200, 139
local MENU_EAST, MENU_WEST, OPTION_CROSS = 50, 51, 1
local TRAINING_DUMMY = 40

local EAST = { -279.0, 0.45, 699.0 }   -- Jory at the east landing
local WEST = { -346.0, 0.43, 686.0 }   -- Old Tam at the west landing
local EAST_ARRIVAL = { -282.0, 1.0, 695.0 }
local WEST_ARRIVAL = { -343.0, 1.0, 690.0 }

local function Port(p, dx, dz)
	GM.Worldport(0, p[1] + (dx or 0), p[2] + 0.6, p[3] + (dz or 0), 0)
	Sleep(500)
end

local function Near(p, range)
	local dx, dz = GetPosX(me) - p[1], GetPosZ(me) - p[3]
	return dx * dx + dz * dz <= range * range
end

local function Ferryman(entry, p)
	local g = FindNearestUnitByEntry(entry, p[1], p[2], p[3])
	Assert(g ~= nil, "ferryman " .. entry .. " should stand at his landing")
	Assert(GetDistance(me, g) < 8, "ferryman " .. entry .. " should stand within reach of the landing")
	return g
end

GM.LevelUp(6 - GetLevel(me))
GM.Godmode(true)

-- A fresh character just saw its intro, and a finished cutscene blocks the next for 30 s.
Sleep(31000)

-- East -> west
Port(EAST, -2, -2)
local jory = Ferryman(JORY, EAST)
local cutscenesBefore = CutsceneStartCount()
SelectGossipOption(jory, MENU_EAST, OPTION_CROSS)
Assert(WaitUntil(function() return Near(WEST_ARRIVAL, 10) end, 10000, "carried to the west bank"),
	"the east ferryman should carry the player to the west landing")
-- The camera flight over the river follows the teleport (the client auto-skips it).
Assert(WaitUntil(function() return CutsceneStartCount() > cutscenesBefore end, 5000, "ferry camera flight"),
	"the crossing should play the river camera flight")
Assert(LastCutsceneId() == 10, "the east-to-west crossing plays cutscene 10, got " .. tostring(LastCutsceneId()))

-- West -> east
Sleep(1500)
local tam = Ferryman(TAM, WEST)
SelectGossipOption(tam, MENU_WEST, OPTION_CROSS)
Assert(WaitUntil(function() return Near(EAST_ARRIVAL, 10) end, 10000, "carried to the east bank"),
	"Old Tam should carry the player to the east landing")

-- In combat: no crossing. A training dummy is spawned at the landing and attacked.
local dummy = GM.CreateMonster(TRAINING_DUMMY)
-- The dummy spawns on top of us; step aside so the in-front check passes.
GM.Worldport(0, GetPosX(me) + 3, GetPosY(me), GetPosZ(me), 0)
FaceUnit(dummy)
TargetUnit(dummy)
StartAttack(dummy)
Assert(WaitUntil(function() return MeleeSwingCount(dummy) > 0 end, 8000, "swinging at the dummy"), "need to be in combat")
jory = Ferryman(JORY, EAST)
local saysBefore = GetSayCount(jory)
SelectGossipOption(jory, MENU_EAST, OPTION_CROSS)
Assert(WaitUntil(function() return GetSayCount(jory) > saysBefore end, 5000, "ferry hand refuses"),
	"the ferry hand should say why he does not cast off while the player fights")
Log("refusal: " .. GetLastSay(jory))
Sleep(2000)
Assert(Near(EAST_ARRIVAL, 15), "a player in combat must not be carried across")
StopAttack()
GM.DestroyMonster(dummy)

-- Reconnect right after a crossing: the player stands on the far bank.
Sleep(12000) -- let combat drop
SelectGossipOption(Ferryman(JORY, EAST), MENU_EAST, OPTION_CROSS)
Assert(WaitUntil(function() return Near(WEST_ARRIVAL, 10) end, 10000, "carried to the west bank again"), "crossing after combat")
-- Drop the session the way a real player gets dropped: a second login on the same account displaces it.
ExpectDisconnect()
Assert(LoginElsewhere(15000), "second login should be accepted")
Assert(WaitUntil(function() return IsDisconnected() end, 15000, "session displaced"), "first session should be kicked")
Assert(Reconnect(30000), "reconnect")
me = Me()
Assert(WaitUntil(function() return Near(WEST_ARRIVAL, 15) end, 10000, "on the west bank after reconnect"),
	"after a reconnect the player should stand on the bank the ferry brought them to")

Log("ferry ok")

-- e2e-class: 1
--
-- Regression: Charge at a target right behind a fence. The target is in range and in line of
-- sight, but the only way there leads out of the field and all around it, and the warrior used
-- to run the whole detour. The cast has to fail with FailedNoPath (32) when the path is more
-- than 50% longer than the spell range.
--
-- The spot is a real one: a fenced field on map 0 with Field Crows on the other side, 12 units
-- straight across the fence, but about 71 units to walk (Charge has a range of 35).

local CHARGE = 48
local TRAINING_DUMMY = 40
local FAILED_NO_PATH = "failed:32"

local me = Me()
if GetLevel(me) < 10 then
	GM.LevelUp(10 - GetLevel(me))
	Assert(WaitUntil(function() return GetLevel(me) >= 10 end, 10000, "leveled up for Charge"),
		"player should reach level 10 for the Charge level requirement")
end

GM.LearnSpell(CHARGE)
Assert(WaitUntil(function() return HasSpell(CHARGE) end, 10000, "Charge learned"),
	"player should know Charge after GM.LearnSpell")

-- Stubble Boars wander near the field. One that attacks puts us in combat, and Charge then fails
-- with FailedAffectingCombat before any path is looked at, so stay unseen while we are out here.
local startX, startY, startZ = GetPosX(me), GetPosY(me), GetPosZ(me)
GM.Invisible(true)

-- The monster spawns at the player's position: behind the fence first, then step across.
GM.Worldport(0, -764.4, 17.8, 729.6, 0)
local dummy = GM.CreateMonster(TRAINING_DUMMY)
GM.Worldport(0, -764.4, 22.4, 717.6, 0)
Assert(WaitUntil(function() return UnitExists(dummy) and GetDistance(me, dummy) > 10 end, 10000, "across the fence"),
	"player should stand on the other side of the fence")
Assert(GetDistance(me, dummy) < 20, "the dummy should be well within Charge range")

TargetUnit(dummy)
CastSpell(CHARGE, dummy)
Assert(WaitUntil(function()
	local result = LastCastResult()
	return result == "ok" or result:find("failed") ~= nil
end, 10000, "Charge cast finished"), "cast should finish within 10s")

Assert(LastCastResult() == FAILED_NO_PATH, "Charge should fail without a short path, got: " .. LastCastResult())

GM.DestroyMonster(dummy)

-- The next scenario reuses this character: leave it visible and away from the boars.
GM.Worldport(0, startX, startY, startZ, 0)
GM.Invisible(false)

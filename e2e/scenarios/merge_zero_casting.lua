-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgd
-- e2e-timeout: 240
--
-- The time is up while the player casts. The spell is interrupted.

COMPANION = "Crowdmgda"
dofile("e2e/shared/merging.lua")

local FIREBALL = 4
local own, other = SetUpShards()
GM.LearnSpell(FIREBALL)
Eventually(function() return HasSpell(FIREBALL) end, 10000, "the spell")
local dummy = GM.CreateMonster(40)
GM.Worldport(0, GetPosX(Me()) + 8, GetPosY(Me()), GetPosZ(Me()), 0)
Eventually(function() return GetDistance(Me(), dummy) > 5 end, 10000, "some distance")
TargetUnit(dummy)
Close(own, 8)

-- One spell after the other until the character is gone.
local casts = 0
Eventually(function()
	if GetShardChanges() > 0 then
		return true
	end
	if LastCastResult() ~= "pending" and UnitExists(dummy) then
		FaceUnit(dummy)
		CastSpell(FIREBALL, dummy)
		casts = casts + 1
	end
	return false
end, 40000, "the move")
Assert(casts > 1, "the character should have cast")
CheckMoved(own, other, 0)

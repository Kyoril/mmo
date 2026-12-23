-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgb
-- e2e-timeout: 240
--
-- The time is up in the middle of a fight, while the player casts and has temporary creatures. Before that, the fight
-- holds even a wanted switch up. At zero the fight ends, the spell is interrupted and the creatures stay behind.

COMPANION = "Crowdmgba"
dofile("e2e/shared/merging.lua")

local FIREBALL = 4
local RAISE_SKELETONS, RISEN_SKELETON = 300, 120
local own, other = SetUpShards()
GM.LearnSpell(FIREBALL)
GM.LearnSpell(RAISE_SKELETONS)
Eventually(function() return HasSpell(FIREBALL) and HasSpell(RAISE_SKELETONS) end, 10000, "the spells")

-- The target survives a fireball, so there is something to cast at until the end.
local target = GM.CreateMonster(40)
GM.Worldport(0, GetPosX(Me()) + 8, GetPosY(Me()), GetPosZ(Me()), 0)
Eventually(function() return GetDistance(Me(), target) > 5 end, 10000, "some distance")

Close(own, 15)
CastSpell(RAISE_SKELETONS, Me())
Eventually(function() return CountUnitsOwnedBy(Me(), RISEN_SKELETON) > 0 end, 10000, "skeletons")
StartFight()
SwitchWorldNow()
Sleep(2000)
Assert(InCombat(), "the fight should go on")
CheckSeamless(0, 0, "in the fight")

-- One spell after the other until the character is gone.
StopAttack()
local casts = 0
Eventually(function()
	if GetShardChanges() > 0 then
		return true
	end
	if LastCastResult() ~= "pending" and LastCastResult() ~= "started" and UnitExists(target) then
		TargetUnit(target)
		FaceUnit(target)
		CastSpell(FIREBALL, target)
		casts = casts + 1
	end
	return false
end, 40000, "the move")
Assert(casts > 1, "the character should have cast")
CheckMoved(own, other, 0)
Assert(CountUnitsOwnedBy(Me(), RISEN_SKELETON) == 0, "the skeletons should have stayed behind")
Eventually(function() return not InCombat() end, 5000, "the end of the fight")

-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mge
-- e2e-timeout: 240
--
-- A dead character moves as well. It is still dead afterwards and can be revived.

COMPANION = "Crowdmgea"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards()
GM.Godmode(false)
Close(own, 8)
TargetUnit(Me())
GM.DamageTarget(100000)
Eventually(function() return not IsAlive(Me()) end, 5000, "death")
Eventually(function() return GetShardChanges() == 1 and UnitExists(Me()) end, 40000, "the move")
Sleep(1000)
Assert(not IsAlive(Me()), "the character should still be dead")
Assert(GM.GetShards().own == other, "the player should be in the other shard")
CheckSeamless(1, 0, "after the move")
GM.Revive()
Eventually(function() return IsAlive(Me()) end, 10000, "the revival")
CheckMoved(own, other, 0)

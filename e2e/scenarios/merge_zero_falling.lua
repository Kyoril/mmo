-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgf
-- e2e-timeout: 240
--
-- The time is up while one player falls and another one is dead. The first lands before it moves. The dead one moves as
-- well, is still dead afterwards and can be revived.

COMPANION = "Crowdmgfa"
dofile("e2e/shared/merging.lua")
dofile("e2e/shared/falling.lua")

local own, other = SetUpShards("b")
local dead = Companion("b")
Eventually(function() return Sees(dead) end, 10000, "the partner")
Tell(dead, "die")
Eventually(function() return not IsAlive(FindUnitByName(dead)) end, 10000, "a dead partner")

local ground = GetPosY(Me())
Close(own, 5)
Sleep(3500)
FallFrom(60)
Eventually(IsFalling, 3000, "a fall")
while IsFalling() do
	Assert(GetShardChanges() == 0, "nobody is moved in midair")
	Sleep(50)
end
CheckMoved(own, other, 0)
Assert(math.abs(GetPosY(Me()) - ground) < 3, "the character should be on the ground")

Eventually(function() return Sees(dead) end, 20000, "the dead player in the other shard")
Assert(not IsAlive(FindUnitByName(dead)), "the other player should still be dead")
TargetUnit(FindUnitByName(dead))
GM.Revive()
Eventually(function() return IsAlive(FindUnitByName(dead)) end, 10000, "the revival")

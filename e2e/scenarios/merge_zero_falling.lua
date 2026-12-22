-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgf
-- e2e-timeout: 240
--
-- The time is up while the character falls. It lands first.

COMPANION = "Crowdmgfa"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards()
local ground = GetPosY(Me())
Close(own, 5)
Sleep(3500)
GM.Worldport(0, GetPosX(Me()), ground + 60, GetPosZ(Me()), 0)
Sleep(300)
SetLandingHeight(ground)
Jump()
Eventually(IsFalling, 3000, "a fall")
while IsFalling() do
	Assert(GetShardChanges() == 0, "nobody is moved in midair")
	Sleep(50)
end
CheckMoved(own, other, 0)
Assert(math.abs(GetPosY(Me()) - ground) < 3, "the character should be on the ground")

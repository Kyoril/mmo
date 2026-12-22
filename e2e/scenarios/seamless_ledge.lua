-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sle
-- e2e-timeout: 240
--
-- The character steps off a ledge while it is between two nodes. It arrives falling, lands and walks on, and
-- the new node neither sets it back nor throws it out.

COMPANION = "Crowdslea"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
local homeX, homeY, homeZ = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())
SetConnectionDelay(0, 200)
OnNextSwitch("fall")
GM.GotoShard((OtherShards())[1])
Eventually(function() return GetShardChanges() == 1 end, 30000, "the change")
SetConnectionDelay(0, 0)
Assert(WaitUntilLanded(10), "the character should land")
Assert(math.abs(GetPosX(Me()) - homeX) < 2 and math.abs(GetPosZ(Me()) - homeZ) < 2, "the character should not have been set back")
Assert(MoveTo(homeX + 12, homeY, homeZ, 15000), "the character should walk on")
Sleep(1000)
Assert(math.abs(GetPosX(Me()) - homeX - 12) < 2, "the walk should stand")
CheckSeamless(1, 0, "after the ledge")
CheckNodeWorks("after the ledge")

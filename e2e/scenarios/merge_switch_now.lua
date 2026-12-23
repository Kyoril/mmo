-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mga
-- e2e-timeout: 240
--
-- A shard closes in ten minutes and the player does not want to wait: it goes at once and notices nothing else.

COMPANION = "Crowdmgaa"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards()
SwitchWorldNow()
Sleep(1000)
Assert(GM.GetShards().own == own, "without a closing shard there is nothing to switch from")

Close(own, 600)
Sleep(3000)
CheckSeamless(0, 0, "while waiting")
SwitchWorldNow()
CheckMoved(own, other, 0)

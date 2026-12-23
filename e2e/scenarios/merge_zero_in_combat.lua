-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgb
-- e2e-timeout: 240
--
-- The time is up in the middle of a fight. The fight ends and the player goes on in the other shard.

COMPANION = "Crowdmgba"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards()
Close(own, 12)
StartFight()
SwitchWorldNow()
Sleep(2000)
Assert(InCombat(), "the fight should go on")
CheckSeamless(0, 0, "in the fight")
CheckMoved(own, other, 0)
Eventually(function() return not InCombat() end, 5000, "the end of the fight")

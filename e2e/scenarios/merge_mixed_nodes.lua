-- e2e-stack: mixedmerging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgm
-- e2e-timeout: 240
--
-- One of the nodes can only be reached through the realm. The move needs a loading screen, also out of a fight.

COMPANION = "Crowdmgma"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards()
Close(own, 12)
StartFight()
CheckMoved(own, other, 1)
Eventually(function() return not InCombat() end, 5000, "the end of the fight")

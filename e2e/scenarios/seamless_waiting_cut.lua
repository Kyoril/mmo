-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: swc
-- e2e-timeout: 240
--
-- The connection to the other node breaks while the client waits there. Nothing happens to the player, and
-- the next attempt succeeds.

COMPANION = "Crowdswca"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
SetConnectionDelay(4000, 0)
JoinGroup()
Sleep(1500)
local dummy = StartFight()
Eventually(IsWaitingNodeConnected, 15000, "the client waiting at the other node")
SetConnectionDelay(0, 0)
CutWaitingNode()
Sleep(1000)
StopFight(dummy)
Sleep(3000)
CheckSeamless(0, 0, "after the cut")
CheckNodeWorks("after the cut")

Eventually(function() return Sees(COMPANION) end, 60000, "the group together at the next attempt")
CheckSeamless(1, 0, "after the next attempt")
LeaveParty()

-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sun
-- e2e-timeout: 240
--
-- The client cannot reach the other node. The player notices nothing and plays on; the realm tries again
-- later, and never shows a loading screen on its own.

COMPANION = "Crowdsuna"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
SetWaitingNodeUnreachable(true)
JoinGroup()
Eventually(IsInParty, 10000, "the party")
for _ = 1, 5 do
	Sleep(1000)
	CheckNodeWorks("while the other node is out of reach")
end
CheckSeamless(0, 0, "while the other node is out of reach")

SetWaitingNodeUnreachable(false)
Eventually(function() return Sees(COMPANION) end, 90000, "the group together at the next attempt")
CheckSeamless(1, 0, "after the next attempt")
CheckNodeWorks("after the change")
LeaveParty()

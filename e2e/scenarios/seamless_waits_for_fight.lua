-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: swf
-- e2e-timeout: 240
--
-- A fight that begins while the change is being prepared holds it up. Nothing happens to the player, who
-- waits at the other node all the time, and goes there as soon as the fight is over.

COMPANION = "Crowdswfa"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()

-- The client learns late that it is to connect to the other node, which leaves time for a fight.
SetConnectionDelay(4000, 0)
JoinGroup()
Sleep(1500)
local dummy = StartFight()
Eventually(IsWaitingNodeConnected, 15000, "the client waiting at the other node")
SetConnectionDelay(0, 0)
for _ = 1, 10 do
	Sleep(500)
	Assert(InCombat(), "the fight should go on")
	CheckSeamless(0, 0, "during the fight")
end
CheckNodeWorks("during the fight")

StopFight(dummy)
Eventually(function() return Sees(COMPANION) end, 15000, "the group together soon after the fight")
CheckSeamless(1, 0, "after the fight")
CheckNodeWorks("after the change")
LeaveParty()

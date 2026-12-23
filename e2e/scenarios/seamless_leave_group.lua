-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: slg
-- e2e-timeout: 240
--
-- The player leaves the group while the character is on its way to the group. It arrives all the same, and the
-- node of the new shard knows that there is no group.

COMPANION = "Crowdslga"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
SetConnectionDelay(0, 200)
OnNextSwitch("leave_group")
JoinGroup()
Eventually(function() return GetShardChanges() == 1 end, 30000, "the change")
SetConnectionDelay(0, 0)
Eventually(function() return not IsInParty() end, 10000, "no party")
CheckSeamless(1, 0, "after leaving")
CheckNodeWorks("after leaving")

-- And again, now that the character stands next to the companion.
JoinGroup()
Eventually(IsInParty, 10000, "the party again")
Sleep(3000)
CheckSeamless(1, 0, "after joining again")
LeaveParty()

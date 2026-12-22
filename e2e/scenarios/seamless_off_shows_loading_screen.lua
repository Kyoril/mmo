-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sof
-- e2e-timeout: 240
--
-- With the seamless change switched off, a group move shows the loading screen as before.

COMPANION = "Crowdsofa"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
GM.SetSubsystem("SEAMLESS_SHARDS", false)
Eventually(function() return not IsSubsystemAvailable("SEAMLESS_SHARDS") end, 10000, "the seamless change switched off")
JoinGroup()
local isTogether = WaitUntil(function() return Sees(COMPANION) end, 30000, "the group together")
GM.SetSubsystem("SEAMLESS_SHARDS", true)
Assert(isTogether, "the group should come together")
CheckSeamless(0, 1, "after the change")
CheckNodeWorks("after the change")
LeaveParty()
Eventually(function() return IsSubsystemAvailable("SEAMLESS_SHARDS") end, 10000, "the seamless change switched on again")

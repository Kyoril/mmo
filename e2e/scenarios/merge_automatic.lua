-- e2e-stack: automerge
-- e2e-companions: 3 seamless
-- e2e-own-character: mgl
-- e2e-timeout: 240
--
-- Two half-empty shards merge without any order.

COMPANION = "Crowdmgla"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards()
Eventually(function()
	local _, count = PlayersPerShard()
	return count == 1
end, 90000, "a single shard")
Eventually(function() return UnitExists(Me()) and Sees(COMPANION) end, 10000, "the companion")
Assert(GetShardChanges() + GetLoadingScreens() <= 1 and GetLoadingScreens() == 0, "at most one seamless change")
Assert(not IsClosing(), "there should be no notice any more")
CheckNodeWorks("after the merge")

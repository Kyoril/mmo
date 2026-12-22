-- e2e-stack: onenode
-- e2e-companions: 1 seamless
-- e2e-own-character: ssn
-- e2e-timeout: 240
--
-- Both shards run on one world node. The change works the same.

COMPANION = "Crowdssna"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
JoinGroup()
Eventually(function() return Sees(COMPANION) end, 30000, "the group together")
CheckSeamless(1, 0, "after joining")
CheckNodeWorks("after joining")
LeaveParty()
for round = 2, 3 do
	local others = OtherShards()
	if #others == 0 then
		break
	end
	GM.GotoShard(others[1])
	Eventually(function() return GetShardChanges() == round end, 20000, "round " .. round .. ": the other shard")
	CheckSeamless(round, 0, "round " .. round)
	CheckNodeWorks("round " .. round)
end

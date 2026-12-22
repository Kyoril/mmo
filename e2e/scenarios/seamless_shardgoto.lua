-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: ssg
-- e2e-timeout: 240
--
-- A game master changes the shard at once: without a loading screen if the character may go, with one otherwise.

COMPANION = "Crowdssga"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
for round = 1, 4 do
	local others, own = OtherShards()
	GM.GotoShard(others[1])
	Eventually(function() return GetShardChanges() == round end, 20000, "round " .. round .. ": the other shard")
	Assert(GM.GetShards().own == others[1], "round " .. round .. ": the character should be in the chosen shard")
	CheckSeamless(round, 0, "round " .. round)
	CheckNodeWorks("round " .. round)
end

local others = OtherShards()
StartFight()
GM.GotoShard(others[1])
Eventually(function() return GetLoadingScreens() == 1 and UnitExists(Me()) and GM.GetShards().own == others[1] end, 30000, "the other shard with a loading screen")
CheckSeamless(4, 1, "during a fight")
CheckNodeWorks("after the loading screen")

-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgj
-- e2e-timeout: 240
--
-- Whoever logs out of a closing shard comes back in the shard where a place is held.

COMPANION = "Crowdmgja"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards("b")
Close(own, 600)
local entered = Relogin()
Log("entered " .. tostring(entered) .. " times")
Eventually(function() return UnitExists(Me()) and Sees(COMPANION) end, 40000, "the companion's shard")
Assert(GM.GetShards().own == other, "the player should be in the other shard")
Assert(not IsClosing(), "there should be no notice any more")
Tell(Companion("b"), "switch")
Eventually(function() return ShardState(own) == "gone" end, 30000, "the end of the shard")
CheckNodeWorks("after the login")

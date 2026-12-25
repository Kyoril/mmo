-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgv
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- The time is up while two players fall, and the world node with the only other shard dies before they land.
-- The own shard stays open, and everything works in there as before.
-- The realm waits five seconds for a node that is gone before it gives it up.

COMPANION = "Crowdmgva"
dofile("e2e/shared/merging.lua")
dofile("e2e/shared/kill_node.lua")
dofile("e2e/shared/falling.lua")

local own = SetUpShards("b")
local partner = Companion("b")
local port = GetNodePort()
Eventually(function() return Sees(partner) end, 10000, "the partner")
Close(own, 5)
Sleep(3000)
Tell(partner, "fall 250")
FallFrom(250)
Sleep(2700)
Assert(IsFalling() and GetShardChanges() == 0, "the player should still fall in the own shard")
KillNodeAtPort(port % 2 == 0 and port + 1 or port - 1)
Eventually(function() return GetWorldClosing().type == "open" end, 10000, "the news that the shard stays open")
Eventually(function() return not IsFalling() end, 20000, "the landing")
Sleep(1000)
Assert(GM.GetShards().own == own and ShardState(own) == "open", "the player should be in its open shard")

Eventually(function() return Sees(partner) end, 10000, "the partner")
Tell(partner, "trade")
Sleep(500)
TradeWith(FindUnitByName(partner))
Eventually(IsTrading, 5000, "a trade in the shard that stays open")
CheckNodeWorks("in the shard that stays open")

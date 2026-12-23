-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgk
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- The world node with the only other shard dies during the countdown. The own shard stays open.

COMPANION = "Crowdmgka"
dofile("e2e/shared/merging.lua")
dofile("e2e/shared/kill_node.lua")

local own, other = SetUpShards()
Close(own, 20)
-- The other of the two nodes has the neighbouring port.
local port = GetNodePort()
KillNodeAtPort(port % 2 == 0 and port + 1 or port - 1)
Eventually(function() return GetWorldClosing().type == "open" end, 15000, "the news that the shard stays open")
Assert(ShardState(own) == "open", "the shard should be open, is " .. ShardState(own))
Sleep(22000)
Assert(GM.GetShards().own == own, "the player should still be there")
CheckSeamless(0, 0, "after the countdown")
CheckNodeWorks("after the countdown")

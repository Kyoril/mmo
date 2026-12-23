-- e2e-stack: retiring
-- e2e-companions: 1 seamless
-- e2e-own-character: rna
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- The node with the only shard of the map retires: a new shard opens on the other node, everybody goes there without a
-- loading screen, and the empty node shuts down.

COMPANION = "Crowdrnaa"
dofile("e2e/shared/retiring.lua")

GM.Godmode(true)
Eventually(function() return Sees(COMPANION) end, 60000, "the companion")
local own, other = NodeNames()
local port, shard = GetNodePort(), GM.GetShards().own

Assert(Rest("/nodes/retire", "name=Nowhere"):find("UNKNOWN_NODE"), "an unknown node should be refused")

local function IsRetiring(name)
	for _, node in ipairs(GM.GetNodes()) do
		if node.name == name then
			return node.retiring
		end
	end
	return nil
end

GM.RetireNode(own, 8)
Eventually(function() return IsRetiring(own) end, 10000, "the node retires by the command of a game master")
Assert(Rest("/nodes/retire", "name=" .. other):find("No other node hosts map"), "the last node should stay")
Assert(NodeInfo(own).state == "retiring", "the node should be listed as retiring")

Eventually(function() return GetWorldClosing().type == "countdown" end, 60000, "the countdown")
Assert(GM.GetShards().own == shard, "the player should still be in the old shard")
Eventually(function() return GetNodePort() ~= 0 and GetNodePort() ~= port end, 30000, "the other node")
Eventually(function() return Sees(COMPANION) end, 20000, "the companion on the other node")
Assert(GM.GetShards().own ~= shard, "the player should be in the new shard")
Assert(GetLoadingScreens() == 0, "there should be no loading screen, but there were " .. GetLoadingScreens())
CheckNodeWorks("on the other node")

Eventually(function() return NodeInfo(own) == nil end, 30000, "the end of the empty node")
Sleep(7000)
Assert(NodeInfo(own) == nil, "the node should not come back")
CheckNodeWorks("after the end of the old node")

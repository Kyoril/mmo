-- e2e-stack: retiring
-- e2e-own-character: rnb
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- A node with a dungeon retires: the player in there hears nothing about it and may finish it. Afterwards it is on the other node.

dofile("e2e/shared/retiring.lua")

GM.Godmode(true)
local x, y, z = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
Eventually(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) + 17) < 3 and GetNodePort() ~= 0 end, 30000, "the dungeon")
local own, other = NodeNames()

Assert(Rest("/nodes/retire", "name=" .. own .. "&countdown=5"):find("SUCCESS"), "the node should retire")
Sleep(12000)
Assert(GetWorldClosing().type ~= "countdown", "there should be no notice in a dungeon")
local node = NodeInfo(own)
Assert(node and node.state == "retiring" and node.dungeons == 1, "the node should wait for the dungeon")
Assert(node.text:find(OwnName()), "the player should be named")
CheckNodeWorks("in the dungeon")

GM.Worldport(0, x, y, z, 0)
Eventually(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) - x) < 3 and GetNodePort() ~= 0 end, 40000, "the way out")
Assert(NodeNames() == other, "the player should be on the other node")
Assert(NodeInfo(own).players == 0, "nobody should be left on the node")

Assert(Rest("/nodes/retire/cancel", "name=" .. own):find("SUCCESS"), "retiring should be called off")
Assert(NodeInfo(own).state == "active", "the node should be back in the pool")
Assert(Rest("/nodes/retire/cancel", "name=" .. own):find("NOT_RETIRING"), "there should be nothing left to call off")

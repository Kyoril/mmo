-- e2e-stack: merging
-- e2e-own-character: crb
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- The world node with the player's dungeon dies. The player gets out where it went in, not into the middle of a new dungeon.

dofile("e2e/shared/kill_node.lua")

local CONNECTION_LOST = 3

GM.Godmode(true)
local x, z = GetPosX(Me()) + 4, GetPosZ(Me())
GM.Worldport(0, x, GetPosY(Me()), z, 0)
Assert(WaitUntil(function() return math.abs(GetPosX(Me()) - x) < 1 end, 10000, "the place outside"), "the player should stand outside")
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
Assert(WaitUntil(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) + 17) < 3 end, 30000, "the dungeon"), "the player should be in the dungeon")
-- The character is saved in there.
Sleep(12000)

ExpectDisconnect()
KillNodeAtPort(GetNodePort())
Assert(WaitUntil(IsDisconnected, 30000, "out of the world"), "the realm should take the character out of the world")
Assert(LastEnterWorldFailure() == CONNECTION_LOST, "the reason should be the lost connection, is " .. LastEnterWorldFailure())

Assert(Reconnect(60000), "the character should get back into the world")
Assert(math.abs(GetPosX(Me()) - x) < 1.5 and math.abs(GetPosZ(Me()) - z) < 1.5,
	"the player should stand outside at " .. x .. ", " .. z .. ", not at " .. GetPosX(Me()) .. ", " .. GetPosZ(Me()))

-- e2e-own-character: rdg
-- e2e-timeout: 240
--
-- A player without a group loses the connection in a dungeon and logs in again while the instance still runs. The
-- player gets back into the same instance, not out of the dungeon and not into a new one. The same holds for a player who
-- loses the connection outside and walks in again afterwards.

-- A world server never gives a guid twice: the boss next to the player has another one in another instance. A creature
-- made for the test is no proof, the boss hits it with its area attacks and may kill it.
local OSWIN = 86
local homeX, homeY, homeZ = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())

GM.Godmode(true)
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
Assert(WaitUntil(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) + 17) < 3 end, 30000, "the dungeon"), "the player should be in the dungeon")
Assert(WaitUntil(function() return FindUnitByEntry(OSWIN) ~= nil end, 10000, "the boss"), "the boss should be there")
local oswin = FindUnitByEntry(OSWIN)
-- The character is saved in there.
Sleep(12000)

ExpectDisconnect()
Assert(LoginElsewhere(15000), "second login should be accepted")
Assert(WaitUntil(IsDisconnected, 15000, "session displaced"), "first session should be kicked")
Assert(Reconnect(30000), "the character should get back into the world")
Sleep(1000)
Assert(math.abs(GetPosX(Me()) + 17) < 3 and math.abs(GetPosZ(Me()) + 32) < 3,
	"the player should still be in the dungeon, not at " .. GetPosX(Me()) .. ", " .. GetPosZ(Me()))
Assert(WaitUntil(function() return UnitExists(oswin) end, 10000, "the same boss"), "it should be the same instance, with the same boss in it")

GM.Worldport(0, homeX, homeY, homeZ, 0)
Assert(WaitUntil(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) - homeX) < 3 end, 30000, "the way out"), "the player should be outside")
ExpectDisconnect()
Assert(LoginElsewhere(15000), "another login should be accepted")
Assert(WaitUntil(IsDisconnected, 15000, "session displaced"), "the session should be kicked again")
Assert(Reconnect(30000), "the character should get back into the world again")
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
Assert(WaitUntil(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) + 17) < 3 end, 30000, "the dungeon again"), "the player should be in the dungeon again")
Assert(WaitUntil(function() return UnitExists(oswin) end, 10000, "the same boss again"), "it should still be the same instance")

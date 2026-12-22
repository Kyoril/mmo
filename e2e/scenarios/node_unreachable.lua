-- e2e-own-character: nun
-- e2e-timeout: 180
--
-- The client cannot reach the world node, as behind a firewall: the login ends in character selection with
-- a reason instead of an endless loading screen, and works again once the node can be reached.

local WORLD_UNAVAILABLE = 0
local CLOSED_PORT = 1

ExpectDisconnect()
Assert(LoginElsewhere(15000), "a second login should be accepted")
Assert(WaitUntil(IsDisconnected, 15000, "kicked"), "the first session should end")

SetNodePort(CLOSED_PORT)
Assert(not TryReconnect(40000), "nobody gets into the world without the world node")
Assert(LastEnterWorldFailure() == WORLD_UNAVAILABLE, "the world should be reported as unavailable, is " .. LastEnterWorldFailure())

SetNodePort(0)
Assert(Reconnect(60000), "the next login should work")
Assert(IsNodeConnected(), "over the connection to the world node")

-- e2e-own-character: ncc
-- e2e-timeout: 180
--
-- The connection to the world node breaks while the one to the realm is fine: the player lands in
-- character selection with a reason, and gets back into the world where the character stood.

local CONNECTION_LOST = 3

Assert(IsNodeConnected(), "the player should be connected to the world node itself")
local money = GetMoney()
GM.GiveMoney(123)
Assert(WaitUntil(function() return GetMoney() == money + 123 end, 10000, "money"), "the money should arrive")
GM.Worldport(0, GetPosX(Me()) + 5, GetPosY(Me()), GetPosZ(Me()), 0)
Sleep(1500)
local x, z = GetPosX(Me()), GetPosZ(Me())

ExpectDisconnect()
CutNodeConnection()
Assert(WaitUntil(IsDisconnected, 20000, "out of the world"), "the realm should take the character out of the world")
Assert(LastEnterWorldFailure() == CONNECTION_LOST, "the reason should be the lost connection, is " .. LastEnterWorldFailure())

Assert(Reconnect(60000), "the character should get back into the world")
Assert(IsNodeConnected(), "over a new connection to the world node")
Assert(GetMoney() == money + 123, "what happened before the cut should be saved, money is " .. GetMoney())
Assert(math.abs(GetPosX(Me()) - x) < 2 and math.abs(GetPosZ(Me()) - z) < 2, "the character should stand where it stood")

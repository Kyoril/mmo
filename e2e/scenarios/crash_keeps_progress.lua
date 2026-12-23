-- e2e-stack: merging
-- e2e-own-character: cra
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- A world node dies. What happened up to a regular save before is kept: money, items, experience and the place.

dofile("e2e/shared/kill_node.lua")

local CONNECTION_LOST = 3
local LINEN = 1

GM.ClearInventory()
Sleep(500)
local money, x = GetMoney(), GetPosX(Me())
GM.GiveMoney(777)
GM.AddItem(LINEN, 1)
GM.Worldport(0, x + 6, GetPosY(Me()), GetPosZ(Me()), 0)
Assert(WaitUntil(function() return GetMoney() == money + 777 and GetItemCount(LINEN) == 1 and math.abs(GetPosX(Me()) - x - 6) < 1 end, 10000, "the changes"),
	"the character should have money and item")

-- The test stack saves every 10 seconds.
Sleep(12000)
ExpectDisconnect()
KillNodeAtPort(GetNodePort())
Assert(WaitUntil(IsDisconnected, 30000, "out of the world"), "the realm should take the character out of the world")
Assert(LastEnterWorldFailure() == CONNECTION_LOST, "the reason should be the lost connection, is " .. LastEnterWorldFailure())

Assert(Reconnect(60000), "the character should get into the world of the other node")
Assert(WaitUntil(function() return GetItemCount(LINEN) == 1 end, 10000, "the item"), "the item should be kept")
Assert(GetMoney() == money + 777, "the money should be kept, is " .. GetMoney())
Assert(math.abs(GetPosX(Me()) - x - 6) < 1.5, "the character should stand where it stood")

-- e2e-own-character: nct
-- e2e-timeout: 180
--
-- The connection to the old world node breaks while the character changes the map. The node it leaves is
-- of no interest any more, so the character has to arrive all the same.

local homeX, homeY, homeZ = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())
GM.Godmode(true)

for _ = 1, 3 do
	CutNodeOnTransfer()
	GM.Worldport(1, -17.0, 1.3, -32.0, 0)
	Assert(WaitUntil(function() return IsNodeConnected() and UnitExists(Me()) and math.abs(GetPosX(Me()) + 17) < 3 end, 20000, "in the dungeon"),
		"the character should arrive in the dungeon")

	CutNodeOnTransfer()
	GM.Worldport(0, homeX, homeY, homeZ, 0)
	Assert(WaitUntil(function() return IsNodeConnected() and UnitExists(Me()) and math.abs(GetPosX(Me()) - homeX) < 3 end, 20000, "back"),
		"the character should arrive on the first map")
end

local money = GetMoney()
GM.GiveMoney(5)
Assert(WaitUntil(function() return GetMoney() == money + 5 end, 10000, "money"), "the world node should take commands again")
GM.Godmode(false)

-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: slo
-- e2e-timeout: 240
--
-- The player logs out while the character is between two nodes. It is saved and can enter the world again.

COMPANION = "Crowdsloa"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
for round = 1, 3 do
	local others = OtherShards()
	local money = GetMoney()
	OnNextSwitch("logout")
	GM.GotoShard(others[1])
	Eventually(function() return not UnitExists(Me()) end, 20000, "round " .. round .. ": the logout")
	Eventually(function() return UnitExists(Me()) and IsNodeConnected() end, 40000, "round " .. round .. ": the character back in the world")
	Assert(GetMoney() == money, "round " .. round .. ": the money should be the same, is " .. GetMoney())
	CheckNodeWorks("round " .. round)
end

-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sdi
-- e2e-timeout: 240
--
-- The player loses the connection while the character is between two nodes. It is saved and can enter the
-- world again.

COMPANION = "Crowdsdia"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
for round = 1, 3 do
	local others = OtherShards()
	local money = GetMoney()
	ExpectDisconnect()
	OnNextSwitch("disconnect")
	GM.GotoShard(others[1])
	Eventually(IsDisconnected, 20000, "round " .. round .. ": the lost connection")
	Assert(Reconnect(60000), "round " .. round .. ": the character should get back into the world")
	Assert(GetMoney() == money, "round " .. round .. ": the money should be the same, is " .. GetMoney())
	CheckNodeWorks("round " .. round)
end

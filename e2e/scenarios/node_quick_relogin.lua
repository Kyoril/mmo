-- e2e-own-character: nqr
-- e2e-timeout: 180
--
-- Logging out and in again at once must not meet leftovers of the last visit: not its ticket, not its
-- connection, not its character.

local money = GetMoney()
for round = 1, 5 do
	Assert(Relogin(), "round " .. round .. ": the character should get back into the world")
	Assert(IsNodeConnected(), "round " .. round .. ": the connection to the world node should be up")
	GM.GiveMoney(round)
	money = money + round
	Assert(WaitUntil(function() return GetMoney() == money end, 10000, "money"),
		"round " .. round .. ": the money should be right, is " .. GetMoney())
end

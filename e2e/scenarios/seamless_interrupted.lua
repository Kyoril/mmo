-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sir
-- e2e-timeout: 240
--
-- The player goes away or loses a connection while the character is between two nodes: it logs out, the connection to
-- the realm breaks, or the one to the new node. The character is saved, does not get lost and can enter the world again.

COMPANION = "Crowdsira"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()

local function CheckBack(where, money)
	Eventually(function() return UnitExists(Me()) and IsNodeConnected() end, 40000, where .. ": the character in the world")
	Assert(GetMoney() == money, where .. ": the money should be the same, is " .. GetMoney() .. " instead of " .. money)
	CheckNodeWorks(where)
end

-- Twice each: there and back, because the two nodes swap their roles.
for round = 1, 2 do
	local money = GetMoney()
	OnNextSwitch("logout")
	GM.GotoShard((OtherShards())[1])
	Eventually(function() return not UnitExists(Me()) end, 20000, "logout " .. round)
	CheckBack("logout " .. round, money)
end

for round = 1, 2 do
	local money = GetMoney()
	ExpectDisconnect()
	OnNextSwitch("disconnect")
	GM.GotoShard((OtherShards())[1])
	Eventually(IsDisconnected, 20000, "disconnect " .. round)
	Assert(Reconnect(60000), "disconnect " .. round .. ": the character should get back into the world")
	CheckBack("disconnect " .. round, money)
end

-- The character may end up in character selection, as after any lost connection. Each round cuts at another moment.
for round = 1, 3 do
	local where = "cut " .. round
	local money = GetMoney()
	-- What the nodes send arrives late, so the client learns of the change after the cut.
	ExpectDisconnect()
	SetConnectionDelay(0, 500)
	GM.GotoShard((OtherShards())[1])
	Eventually(IsWaitingNodeConnected, 15000, where .. ": the client waiting at the other node")
	Sleep(100 * round)
	CutWaitingNode()
	SetConnectionDelay(0, 0)

	Sleep(4000)
	if IsDisconnected() then
		Log(where .. ": in character selection")
		Assert(Reconnect(60000), where .. ": the character should get back into the world")
	end
	CheckBack(where, money)
end

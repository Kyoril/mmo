-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: scw
-- e2e-timeout: 240
--
-- The connection to the new node breaks at the moment the character is on its way there. The character may
-- end up in character selection, as after any lost connection, but it must not get lost.

COMPANION = "Crowdscwa"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()
for round = 1, 3 do
	local money = GetMoney()
	GM.GiveMoney(round)
	Eventually(function() return GetMoney() == money + round end, 10000, "money")
	local others, own = OtherShards()

	-- What the nodes send arrives late, so the client learns of the change after the cut.
	ExpectDisconnect()
	SetConnectionDelay(0, 500)
	GM.GotoShard(others[1])
	Eventually(IsWaitingNodeConnected, 15000, "the client waiting at the other node")
	Sleep(100 * round)
	CutWaitingNode()
	SetConnectionDelay(0, 0)

	Sleep(4000)
	if IsDisconnected() then
		Log("round " .. round .. ": in character selection")
		Assert(Reconnect(60000), "round " .. round .. ": the character should get back into the world")
	end
	Eventually(function() return UnitExists(Me()) and IsNodeConnected() end, 30000, "round " .. round .. ": the character in the world")
	Assert(GetMoney() == money + round, "round " .. round .. ": the money should be right, is " .. GetMoney())
	CheckNodeWorks("round " .. round)
end

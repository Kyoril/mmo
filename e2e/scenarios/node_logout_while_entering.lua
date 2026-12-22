-- e2e-own-character: nle
-- e2e-timeout: 180
--
-- The player logs out while the world node still waits for the client. The logout has to be answered, and
-- the next login must work.

for round = 1, 3 do
	Assert(Relogin(true), "round " .. round .. ": the character should be in the world after the second login")
	Assert(IsNodeConnected(), "round " .. round .. ": the connection to the world node should be up")
	Sleep(1000)
	Assert(UnitExists(Me()), "round " .. round .. ": the character should stay in the world")
end

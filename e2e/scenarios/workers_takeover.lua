-- e2e-stack: workers
-- e2e-own-character: wta
-- e2e-timeout: 90
--
-- The same account logs in again and lands on the other worker while its character is still in the world. The
-- new session must not load the character before the world node has saved it for the old one, which now takes
-- messages between three processes; unit tests have no world node and no database in the way.
dofile("e2e/shared/workers.lua")

local port = GetRealmPort()
ExpectPlayers(port, 1, OtherWorker(port), 0)

local money = GetMoney() + 777
GM.GiveMoney(777)
Eventually(function() return GetMoney() == money end, 5000, "the money")
local startX, startZ = GetPosX(Me()), GetPosZ(Me())
Assert(MoveTo(startX + 6, GetPosY(Me()), startZ, 15000), "the character should walk")
local x, z = GetPosX(Me()), GetPosZ(Me())
Assert(math.abs(x - startX) > 4, "the character should have moved")

ExpectDisconnect()
SetRealmPort(OtherWorker(port))
Assert(LoginElsewhere(15000), "the second login should be accepted by the login server")
Eventually(IsDisconnected, 15000, "the end of the first session")
Assert(LastKickReason() == "logged_in_elsewhere", "the player should be told why, got " .. LastKickReason())

Assert(Reconnect(30000), "the account should get into the world on the other worker")
Assert(GetRealmPort() == OtherWorker(port), "the new session should be on the other worker")
Assert(GetMoney() == money, "the character should have its money, got " .. GetMoney())
Assert(math.abs(GetPosX(Me()) - x) < 1 and math.abs(GetPosZ(Me()) - z) < 1, "the character should stand where it stopped, got "
	.. GetPosX(Me()) .. " " .. GetPosZ(Me()))
ExpectPlayers(port, 0, OtherWorker(port), 1)

GM.GiveMoney(1)
Eventually(function() return GetMoney() == money + 1 end, 5000, "a working connection to the world node")

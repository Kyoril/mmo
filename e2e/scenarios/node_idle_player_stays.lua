-- e2e-own-character: nip
-- e2e-timeout: 200
--
-- World node and realm drop connections that say nothing for 90 seconds. A player who does nothing at all
-- must not be taken for one of them.

Sleep(100000)
Assert(IsNodeConnected(), "the connection to the world node should still be up")
local money = GetMoney()
GM.GiveMoney(3)
Assert(WaitUntil(function() return GetMoney() == money + 3 end, 10000, "money"), "and still work")

-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgc
-- e2e-timeout: 240
--
-- Two players trade when the time is up. The trade is cancelled and nobody loses or gains anything.

COMPANION = "Crowdmgca"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards("b")
local partner = Companion("b")
GM.GiveMoney(1000)
Sleep(500)
Eventually(function() return Sees(partner) end, 10000, "the partner")
Close(own, 12)
Tell(partner, "trade")
Sleep(500)
TradeWith(FindUnitByName(partner))
Eventually(IsTrading, 5000, "the trade")
OfferMoney(500)
local money = GetMoney()
Eventually(function() return not IsTrading() end, 15000, "the end of the trade")
CheckMoved(own, other, 0)
Eventually(function() return Sees(partner) end, 20000, "the partner in the same shard")
Assert(GetMoney() == money + 7, "the money should be the same apart from the check, is " .. GetMoney() .. " instead of " .. money + 7)

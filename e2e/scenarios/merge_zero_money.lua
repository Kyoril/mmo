-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgc
-- e2e-timeout: 240
--
-- The time is up while two players trade and the realm has not answered yet what one of them took out of a mail. The
-- trade is cancelled and nobody loses or gains anything by it. The money of the mail arrives once.

COMPANION = "Crowdmgca"
dofile("e2e/shared/merging.lua")

local MAILBOX = 11
local MAIL_MONEY = 4321
local COUNTDOWN = 12
local own, other = SetUpShards("b")
local partner = Companion("b")
GM.GiveMoney(1000)
Eventually(function() return Sees(partner) end, 10000, "the partner")

Tell(COMPANION, "mail " .. MAIL_MONEY .. " " .. OwnName())
UseObject(GM.CreateObject(MAILBOX))
Eventually(function()
	RequestMails()
	Sleep(500)
	return GetMailCount() > 0
end, 20000, "the mail")

local closedAt = GetTimeMs()
Close(own, COUNTDOWN)
Tell(partner, "trade")
Sleep(500)
TradeWith(FindUnitByName(partner))
Eventually(IsTrading, 5000, "the trade")
OfferMoney(500)
local money = GetMoney()

-- Just before zero. If it comes too late for this shard, the money is still in the mail, see below.
Eventually(function() return GetTimeMs() - closedAt >= COUNTDOWN * 1000 - 200 end, COUNTDOWN * 1000, "the last moment")
Assert(IsTrading(), "the trade should still be open")
TakeMailMoney(0)
Eventually(function() return not IsTrading() end, 15000, "the end of the trade")

Eventually(function() return UnitExists(Me()) and Sees(COMPANION) end, 60000, "the other shard")
if not WaitUntil(function() return GetMoney() == money + MAIL_MONEY end, 5000, "the money of the mail") then
	Log("the order came too late")
	Assert(GetMoney() == money, "no other amount should arrive")
	UseObject(GM.CreateObject(MAILBOX))
	Sleep(1000)
	RequestMails()
	Sleep(1000)
	Assert(GetMailCount() > 0, "the mail should still be there")
	TakeMailMoney(0)
	Eventually(function() return GetMoney() == money + MAIL_MONEY end, 10000, "the money of the mail in the other shard")
end
Sleep(1000)
Assert(GetMoney() == money + MAIL_MONEY, "the trade should have changed nothing and the mail paid once, there is " .. GetMoney() - money .. " more")
CheckMoved(own, other, 0)
Eventually(function() return Sees(partner) end, 20000, "the partner in the same shard")

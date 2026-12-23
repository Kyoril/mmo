-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mgh
-- e2e-timeout: 240
--
-- The time is up while the realm has not answered yet what the player took out of a mail. The money arrives once.

COMPANION = "Crowdmgha"
dofile("e2e/shared/merging.lua")

local MONEY = 4321
local own, other = SetUpShards()
Tell(COMPANION, "mail " .. MONEY .. " " .. OwnName())
local mailbox = GM.CreateObject(11)
UseObject(mailbox)
Eventually(function()
	RequestMails()
	Sleep(500)
	return GetMailCount() > 0
end, 20000, "the mail")
Close(own, 5)
local money = GetMoney()
Sleep(4800)
TakeMailMoney(0)
Eventually(function() return UnitExists(Me()) and Sees(COMPANION) end, 60000, "the other shard")
if not WaitUntil(function() return GetMoney() == money + MONEY end, 5000, "the money of the mail") then
	-- On a slow connection the order comes after the move, away from the mailbox. The money is still in the mail.
	Log("the order came too late")
	Assert(GetMoney() == money, "no other amount should arrive")
	UseObject(GM.CreateObject(11))
	Sleep(1000)
	RequestMails()
	Sleep(1000)
	Assert(GetMailCount() > 0, "the mail should still be there")
	TakeMailMoney(0)
	Eventually(function() return GetMoney() == money + MONEY end, 10000, "the money of the mail in the other shard")
end
Sleep(1000)
Assert(GetMoney() == money + MONEY, "the money should arrive exactly once")
CheckMoved(own, other, 0)

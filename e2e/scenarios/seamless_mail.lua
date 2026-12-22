-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sml
-- e2e-timeout: 240
--
-- A player takes money out of a mail and leaves for another shard at once. The answer of the realm must not
-- get lost between the two nodes.

COMPANION = "Crowdsmla"
dofile("e2e/shared/seamless.lua")

local MAILBOX = 11
local MONEY = 4321

WaitForTwoShards()
Tell(COMPANION, "mail " .. MONEY .. " " .. OwnName())

local mailbox = GM.CreateObject(MAILBOX)
UseObject(mailbox)
Eventually(function()
	RequestMails()
	Sleep(500)
	return GetMailCount() > 0
end, 20000, "the mail")

local money = GetMoney()
JoinGroup()
TakeMailMoney(0)
GM.DestroyObject(mailbox)

Eventually(function() return Sees(COMPANION) end, 60000, "the group together")
CheckSeamless(1, 0, "after the change")
Eventually(function() return GetMoney() == money + MONEY end, 10000, "the money of the mail, once")
Sleep(1000)
Assert(GetMoney() == money + MONEY, "the money should arrive exactly once")
LeaveParty()

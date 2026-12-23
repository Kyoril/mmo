-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: sgm
-- e2e-timeout: 240
--
-- A player follows its group to another shard three times, and each time something comes in between: a fight, money on
-- its way out of a mail, and leaving the group. After every step the companion goes away to the other shard again: a
-- character that changes the shard more than three times in half an hour no longer follows its group.

COMPANION = "Crowdsgma"
dofile("e2e/shared/seamless.lua")

local MAILBOX = 11
local MONEY = 4321

local function SendCompanionAway()
	if IsInParty() then
		LeaveParty()
		Eventually(function() return not IsInParty() end, 10000, "no party")
	end
	local others = OtherShards()
	Assert(#others == 1, "there should still be another shard")
	Tell(COMPANION, "goto " .. others[1])
	Eventually(function() return not Sees(COMPANION) end, 20000, "the companion in the other shard")
	WaitForTwoShards()
end

WaitForTwoShards()

-- ---------------------------------------------------------------------------------------------
-- A fight that begins while the change is being prepared holds it up. The client waits at the other node all the time,
-- and the character goes there as soon as the fight is over.
-- ---------------------------------------------------------------------------------------------

-- The client learns late that it is to connect to the other node, which leaves time for a fight.
SetConnectionDelay(4000, 0)
JoinGroup()
Sleep(1500)
local bandit = StartFight()
Eventually(IsWaitingNodeConnected, 15000, "the client waiting at the other node")
SetConnectionDelay(0, 0)
for _ = 1, 10 do
	Sleep(500)
	Assert(InCombat(), "the fight should go on")
	CheckSeamless(0, 0, "during the fight")
end
CheckNodeWorks("during the fight")

StopFight(bandit)
Eventually(function() return Sees(COMPANION) end, 15000, "the group together soon after the fight")
CheckSeamless(1, 0, "after the fight")
CheckNodeWorks("after the fight")
SendCompanionAway()

-- ---------------------------------------------------------------------------------------------
-- The player takes money out of a mail and leaves at once. The answer of the realm must not get lost between the nodes.
-- ---------------------------------------------------------------------------------------------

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
CheckSeamless(2, 0, "after the mail")
Eventually(function() return GetMoney() == money + MONEY end, 10000, "the money of the mail, once")
Sleep(1000)
Assert(GetMoney() == money + MONEY, "the money should arrive exactly once")
SendCompanionAway()

-- ---------------------------------------------------------------------------------------------
-- The player leaves the group while the character is on its way. It arrives all the same, and the node of the new shard
-- knows that there is no group.
-- ---------------------------------------------------------------------------------------------

SetConnectionDelay(0, 200)
OnNextSwitch("leave_group")
JoinGroup()
Eventually(function() return GetShardChanges() == 3 end, 30000, "the change")
SetConnectionDelay(0, 0)
Eventually(function() return not IsInParty() end, 10000, "no party")
CheckSeamless(3, 0, "after leaving")
CheckNodeWorks("after leaving")

-- And again, now that the character stands next to the companion.
JoinGroup()
Eventually(IsInParty, 10000, "the party again")
Sleep(3000)
CheckSeamless(3, 0, "after joining again")
LeaveParty()

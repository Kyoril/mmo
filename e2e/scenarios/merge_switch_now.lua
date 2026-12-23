-- e2e-stack: merging
-- e2e-companions: 3 seamless
-- e2e-own-character: mga
-- e2e-timeout: 240
--
-- A shard with two group members closes in ten minutes. One goes at once; the other is asked, stays until it wants to
-- go, and follows. Each notices nothing but the notice, nobody is pulled back, and the empty shard ends.
-- The rules (who is asked, where a place is held, when shards merge on their own) are in test_shard_closing_service.cpp.

COMPANION = "Crowdmgaa"
dofile("e2e/shared/merging.lua")

local own, other = SetUpShards("b")
local member = Companion("b")
Tell(member, OwnName())
Eventually(HasPendingPartyInvitation, 15000, "an invitation")
AcceptPartyInvitation()
Eventually(IsInParty, 5000, "the group")

SwitchWorldNow()
Sleep(1000)
Assert(GM.GetShards().own == own, "without a closing shard there is nothing to switch from")

Close(own, 600)
Tell(member, "switch")
Eventually(function() return GetWorldClosing().type == "group" end, 10000, "the question")
Assert(GetWorldClosing().name == member, "the question should name " .. member .. ", not " .. GetWorldClosing().name)
Eventually(function() return not Sees(member) end, 20000, "the member in the other shard")
Sleep(4000)
CheckSeamless(0, 0, "after the other member has gone")
Assert(IsInParty(), "the group should still exist")

SwitchWorldNow()
CheckMoved(own, other, 0)
Assert(Sees(member), "the group should be together again")
LeaveParty()

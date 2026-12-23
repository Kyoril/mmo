-- e2e-own-character: nai
-- e2e-companions: 1 node_group
-- e2e-timeout: 180
--
-- The player accepts an invitation in the middle of a map change, while no world node has the character. The
-- realm has to survive that, and the player is a member of the group in the new world.

local COMPANION = "Crowdnaia"

GM.Godmode(true)
Assert(WaitUntil(function() return FindUnitByName(COMPANION) ~= nil end, 60000, "the companion"), "the companion should be there")
FindUnitByName("")
Assert(WaitUntil(function() return GetName(Me()) ~= "" end, 10000, "own name"), "the own name should be known")
-- A companion that has only just appeared can miss the first whisper.
local invited = false
for _ = 1, 5 do
	SendChat(GetName(Me()), "whisper", COMPANION)
	invited = WaitUntil(HasPendingPartyInvitation, 4000, "invitation")
	if invited then break end
end
Assert(invited, "the companion should invite")

AcceptPartyOnTransfer()
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
Assert(WaitUntil(function() return math.abs(GetPosX(Me()) + 17) < 3 end, 30000, "arrival"), "the player should arrive")
Assert(WaitUntil(IsInParty, 10000, "party"), "the player should be in the group")

SendChat("dungeon", "whisper", COMPANION)
Assert(WaitUntil(function() return FindUnitByName(COMPANION) ~= nil end, 30000, "together"), "the companion should come to the same instance")
LeaveParty()

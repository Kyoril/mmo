-- e2e-own-character: nge
-- e2e-companions: 1 node_group
-- e2e-timeout: 240
--
-- Two members of a group enter a dungeon at the same moment. They have to meet in there: the instance is
-- fixed when the first of them sets out, not when it arrives.

local COMPANION = "Crowdngea"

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
AcceptPartyInvitation()
Assert(WaitUntil(IsInParty, 10000, "party"), "there should be a party")
local homeX, homeY, homeZ = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())

for round = 1, 3 do
	SendChat("dungeon", "whisper", COMPANION)
	GM.Worldport(1, -17.0, 1.3, -32.0, 0)
	Assert(WaitUntil(function() return math.abs(GetPosX(Me()) + 17) < 3 and FindUnitByName(COMPANION) ~= nil end, 30000, "together"),
		"round " .. round .. ": both should be in the same instance")

	SendChat("back", "whisper", COMPANION)
	GM.Worldport(0, homeX, homeY, homeZ, 0)
	Assert(WaitUntil(function() return math.abs(GetPosX(Me()) - homeX) < 3 and FindUnitByName(COMPANION) ~= nil end, 30000, "back"),
		"round " .. round .. ": both should be back")
end

LeaveParty()
GM.Godmode(false)

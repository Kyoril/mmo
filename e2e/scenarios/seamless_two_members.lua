-- e2e-stack: direct
-- e2e-companions: 2 seamless
-- e2e-own-character: stm
-- e2e-timeout: 240
--
-- Two members of a new group change to its shard at the same moment.

COMPANION = "Crowdstma"
dofile("e2e/shared/seamless.lua")

local SECOND = "Crowdstmb"
GM.Godmode(true)
Eventually(function()
	local players = 0
	for _, shard in ipairs(GM.GetShards().shards) do
		players = players + (shard.map == 0 and shard.players or 0)
	end
	return players == 3 and #OtherShards() == 1
end, 60000, "three players in two shards")

local other = (OtherShards())[1]
local function Send(name)
	-- The names of others arrive late, so give them a moment.
	if WaitUntil(function() return Sees(name) end, 3000, name .. " in the own shard") then
		Tell(name, "goto " .. other)
	end
end
Send(COMPANION)
Send(SECOND)
Eventually(function()
	local list = GM.GetShards()
	for _, shard in ipairs(list.shards) do
		if shard.id == list.own then
			return shard.players == 1
		end
	end
	return false
end, 20000, "both companions in the other shard")

local function Count(name)
	local before = GetWhisperCount()
	Tell(name, "count " .. OwnName())
	Eventually(function() return GetWhisperCount() > before end, 10000, "an answer of " .. name)
	local changes, screens = GetLastWhisper():match("^(%d+) (%d+)$")
	return tonumber(changes), tonumber(screens)
end
local changesA, screensA = Count(COMPANION)
local changesB, screensB = Count(SECOND)

InviteToParty(COMPANION)
InviteToParty(SECOND)
Tell(COMPANION, "accept")
Tell(SECOND, "accept")
Eventually(function() return Sees(COMPANION) and Sees(SECOND) end, 40000, "the group together")

local changes, screens = Count(COMPANION)
Assert(changes == changesA + 1 and screens == screensA, "the first member should have come without a loading screen")
changes, screens = Count(SECOND)
Assert(changes == changesB + 1 and screens == screensB, "the second member should have come without a loading screen")
CheckSeamless(0, 0, "the leader")
LeaveParty()

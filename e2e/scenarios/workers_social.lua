-- e2e-stack: workers
-- e2e-companions: 1 workers_mate
-- e2e-own-character: wso
-- e2e-timeout: 90
--
-- Two players on different workers of one realm whisper, form a group, meet in one shard and found a guild.
-- Unit tests have the services with several buses in one process. Only real processes show the whole way:
-- login server -> worker -> hub, worker -> worker and worker -> world node.
dofile("e2e/shared/workers.lua")

local COMPANION = "Crowdwsoa"
local GUILD_COMMAND_OK = 0

local function Tell(message)
	SendChat(message, "whisper", COMPANION)
end

GM.Godmode(true)
Eventually(function()
	FindUnitByName("")
	return GetName(Me()) ~= ""
end, 10000, "the own name")
local myName = GetName(Me())

-- The login server sends the second player to the other worker.
local myPort = GetRealmPort()
ExpectPlayers(myPort, 1, OtherWorker(myPort), 1)

-- Whispers in both directions.
Tell("answer " .. myName)
Eventually(function() return GetWhisperCount() > 0 end, 5000, "an answer from the other worker")
Assert(GetLastWhisper() == "from " .. OtherWorker(myPort), "the companion should be on the other worker, got: " .. GetLastWhisper())

-- A group brings them together in one shard.
Assert(FindUnitByName(COMPANION) == nil, "they should start in different shards")
Tell("invite " .. myName)
Eventually(HasPendingPartyInvitation, 5000, "an invitation to the group")
AcceptPartyInvitation()
Eventually(function() return IsPartyMemberOnline(COMPANION) end, 5000, "the companion online in the group")
Eventually(function() return FindUnitByName(COMPANION) ~= nil end, 15000, "both in one shard")

-- A guild.
GM.CreateGuild("E2E Workers")
-- The realm does not tell the client that the guild exists.
Eventually(function()
	ClearLastGuildCommandResult()
	GuildInvite(COMPANION)
	WaitUntil(function() return LastGuildCommandResult() ~= -1 end, 1000, "the answer to the invitation")
	return LastGuildCommandResult() == GUILD_COMMAND_OK
end, 10000, "an invitation to the guild")
local messages = GetGuildChatCount()
Tell("guild")
Eventually(function() return GetGuildChatCount() > messages and GetLastGuildChat() == "hello" end, 10000, "a word of the new member")

-- The end of a session reaches the other worker.
Tell("quit")
Eventually(function() return not IsPartyMemberOnline(COMPANION) end, 20000, "the companion offline in the group")
Assert(IsInParty(), "the group should remain")
ExpectPlayers(myPort, 1, OtherWorker(myPort), 0)

LeaveParty()
GuildLeave()
GM.Godmode(false)

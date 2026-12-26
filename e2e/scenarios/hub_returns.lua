-- e2e-stack: workers
-- e2e-companions: 1 workers_mate
-- e2e-own-character: hrt
-- e2e-timeout: 90
-- e2e-kills-server: 1
--
-- The hub dies and another process takes over the realm, while two players of a group are in the world, on different workers. They do not
-- notice more than hub_away.lua shows. Unit tests hold what each part tells the new hub; only real processes show that it lets them in and
-- that everything fits together again.
dofile("e2e/shared/workers.lua")
dofile("e2e/shared/kill_node.lua")

local COMPANION = "Crowdhrta"
local SERVICES_UNAVAILABLE = 2

GM.Godmode(true)
Eventually(function()
	FindUnitByName("")
	return GetName(Me()) ~= ""
end, 10000, "the own name")

-- Later the client may not know it for a moment, when the character has just changed shards.
local ownName = GetName(Me())

-- Whispers to the companion until it answers.
local function ExpectWhisper(timeoutMs, what)
	local whispers = GetWhisperCount()
	Eventually(function()
		SendChat("answer " .. ownName, "whisper", COMPANION)
		return WaitUntil(function() return GetWhisperCount() > whispers end, 1000, "an answer")
	end, timeoutMs, what)
end

local port = GetRealmPort()
ExpectPlayers(port, 1, OtherWorker(port), 1)
SendChat("invite " .. ownName, "whisper", COMPANION)
Eventually(HasPendingPartyInvitation, 5000, "an invitation to the group")
AcceptPartyInvitation()
Eventually(function() return FindUnitByName(COMPANION) ~= nil end, 15000, "both in one shard")

KillHub()
Eventually(function()
	SendChat("answer " .. ownName, "whisper", COMPANION)
	return WaitUntil(function() return GetLastWorldNotice() == SERVICES_UNAVAILABLE end, 1000, "a refusal")
end, 10000, "a refused whisper")
local money, screens = GetMoney(), GetLoadingScreens()
GM.GiveMoney(777)
Eventually(function() return GetMoney() == money + 777 end, 5000, "the money")

RestartHub()
ExpectWhisper(40000, "an answer to a whisper with the new hub")
Assert(not IsDisconnected() and GetLoadingScreens() == screens, "nobody should have left the world")
Assert(FindUnitByName(COMPANION) ~= nil, "both should still be in one shard")
Assert(IsInParty() and IsPartyMemberOnline(COMPANION), "the group should be as it was")
ExpectPlayers(port, 1, OtherWorker(port), 1)
SendChat("step", "party")
Eventually(function() return GetLastPartyChat() == "stepped" end, 20000, "a word of the companion")

-- Another map needs a place from the hub, a login needs everything.
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
Eventually(function() return GetLoadingScreens() == screens + 1 end, 15000, "the other map")
Relogin()
Assert(GetMoney() == money + 777, "the money of the time without a hub should be there, not " .. GetMoney())
ExpectWhisper(10000, "an answer after the login")
SendChat("quit", "party")

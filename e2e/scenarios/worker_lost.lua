-- e2e-stack: workers
-- e2e-companions: 1 workers_mate
-- e2e-own-character: wlo
-- e2e-timeout: 120
-- e2e-kills-server: 1
--
-- A worker dies while its player is in the world. The world node still has the last changes, and another worker
-- writes them before the character is loaded again. Unit tests hold the rules of it; only real processes show that
-- the end of a connection is noticed everywhere, that the login server names another worker and that the database
-- has it all.
dofile("e2e/shared/workers.lua")
dofile("e2e/shared/kill_node.lua")

local COMPANION = "Crowdwloa"
local LINEN = 1
local QUEST = 110 -- has no objective, so it can be turned in if and only if it is in the quest log

local function Tell(message)
	SendChat(message, "whisper", COMPANION)
end

GM.Godmode(true)
Eventually(function()
	FindUnitByName("")
	return GetName(Me()) ~= ""
end, 10000, "the own name")
local myName = GetName(Me())
local port = GetRealmPort()
ExpectPlayers(port, 1, OtherWorker(port), 1)

Tell("invite " .. myName)
Eventually(HasPendingPartyInvitation, 5000, "an invitation to the group")
AcceptPartyInvitation()
Eventually(function() return IsPartyMemberOnline(COMPANION) end, 5000, "the companion online in the group")
Tell("watch " .. myName)

GM.LevelUp(5 - GetLevel(Me()))
GM.ClearInventory()
Eventually(function() return GetItemCount(LINEN) == 0 and GetLevel(Me()) == 5 end, 5000, "level 5 and an empty bag")
local x = GetPosX(Me())
local money = GetMoney() + 777
GM.AcceptQuest(QUEST)
GM.AddItem(LINEN, 1)
GM.GiveMoney(777)
Assert(MoveTo(x + 6, GetPosY(Me()), GetPosZ(Me()), 15000), "the character should walk")
Eventually(function() return GetMoney() == money and GetItemCount(LINEN) == 1 end, 5000, "money and item")
local stoodX, stoodZ = GetPosX(Me()), GetPosZ(Me())

ExpectDisconnect()
KillWorkerAtPort(port)
Eventually(IsDisconnected, 10000, "the end of the connection")

-- As a player does it who tries again until it works. The login server names the worker.
local start = GetTimeMs()
local isBack = false
while not isBack and GetTimeMs() - start < 15000 do
	isBack = TryReconnect(15000)
end
Assert(isBack, "the character should be back in the world within 15 seconds")
Log("back after " .. (GetTimeMs() - start) .. " ms")
Assert(GetRealmPort() == OtherWorker(port), "the login server should name the other worker")

Eventually(function() return GetItemCount(LINEN) == 1 end, 10000, "the item")
Assert(GetMoney() == money, "the money should be kept, is " .. GetMoney())
Assert(math.abs(GetPosX(Me()) - stoodX) < 1.5 and math.abs(GetPosZ(Me()) - stoodZ) < 1.5, "the character should stand where it stood, is at "
	.. GetPosX(Me()) .. " " .. GetPosZ(Me()))
GM.TurnInQuest(QUEST)
Eventually(function() return GetMoney() > money end, 5000, "the reward of the quest, which has to be in the log still")

-- The other player saw it and went on playing. It answers over the one worker that is left.
Eventually(function() return GetLastWhisper() == "gone and back" end, 15000, "the word of the companion")
Assert(IsInParty() and IsPartyMemberOnline(COMPANION), "both should be in the group")
local _, workers = Rest("/workers"):gsub('"id"', "")
Assert(workers == 1, "only the living worker should be listed, not " .. workers)
ExpectPlayers(OtherWorker(port), 2, port, nil)

Tell("quit")
Eventually(function() return not IsPartyMemberOnline(COMPANION) end, 20000, "the companion offline in the group")
LeaveParty()

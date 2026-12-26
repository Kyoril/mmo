-- e2e-stack: workers
-- e2e-companions: 1 workers_mate
-- e2e-own-character: hub
-- e2e-timeout: 90
-- e2e-kills-server: 1
--
-- The hub dies while two players of a group are in the world, on different workers. They go on playing, and what needs the hub is refused.
-- Unit tests hold the rules of it; only real processes show that nobody ends with the hub.
dofile("e2e/shared/workers.lua")
dofile("e2e/shared/kill_node.lua")

local COMPANION = "Crowdhuba"
local LINEN = 1
local SERVICES_UNAVAILABLE = 2

-- Does something the realm has to refuse.
local function ExpectRefused(what, action)
	local notices = GetWorldNoticeCount()
	action()
	Eventually(function() return GetWorldNoticeCount() > notices end, 2000, "an answer to " .. what)
	Assert(GetLastWorldNotice() == SERVICES_UNAVAILABLE, what .. " should be refused because the hub is away, not with " .. GetLastWorldNotice())
end

GM.Godmode(true)
Eventually(function()
	FindUnitByName("")
	return GetName(Me()) ~= ""
end, 10000, "the own name")
local port = GetRealmPort()
ExpectPlayers(port, 1, OtherWorker(port), 1)
SendChat("invite " .. GetName(Me()), "whisper", COMPANION)
Eventually(HasPendingPartyInvitation, 5000, "an invitation to the group")
AcceptPartyInvitation()
Eventually(function() return FindUnitByName(COMPANION) ~= nil end, 15000, "both in one shard")
GM.ClearInventory()
Eventually(function() return GetItemCount(LINEN) == 0 end, 5000, "an empty bag")
local mate = FindUnitByName(COMPANION)

KillHub()
-- The workers have seen it as soon as they refuse a whisper.
Eventually(function()
	SendChat("answer", "whisper", COMPANION)
	return WaitUntil(function() return GetLastWorldNotice() == SERVICES_UNAVAILABLE end, 1000, "a refusal")
end, 10000, "a refused whisper")

-- They play.
local x, mateX, money = GetPosX(Me()), GetPosX(mate), GetMoney()
SendChat("step", "party")
Eventually(function() return GetLastPartyChat() == "stepped" end, 20000, "a word of the companion")
Eventually(function() return GetPosX(mate) > mateX + 4 end, 5000, "the companion where it walked to")
GM.GiveMoney(777)
GM.AddItem(LINEN, 1)
Assert(MoveTo(x + 6, GetPosY(Me()), GetPosZ(Me()), 15000), "the character should walk")
Eventually(function() return GetMoney() == money + 777 and GetItemCount(LINEN) == 1 end, 5000, "money and item")

-- Nobody can hold a place on another map, so the character stays where it is. On the same map it needs none.
x = GetPosX(Me())
ExpectRefused("a teleport to another map", function() GM.Worldport(1, -17.0, 1.3, -32.0, 0) end)
Assert(math.abs(GetPosX(Me()) - x) < 1 and GetLoadingScreens() == 0, "the character should not have left, is at " .. GetPosX(Me()))
GM.Worldport(0, x + 10, GetPosY(Me()), GetPosZ(Me()), 0)
Assert(math.abs(GetPosX(Me()) - x - 10) < 1.5, "a teleport on the same map should work, is at " .. GetPosX(Me()))
Assert(MoveTo(x + 14, GetPosY(Me()), GetPosZ(Me()), 15000), "the character should walk after the teleport")

SendChat("quit", "party")
Assert(not IsDisconnected() and FindUnitByName(COMPANION) ~= nil, "both should be in the world still")

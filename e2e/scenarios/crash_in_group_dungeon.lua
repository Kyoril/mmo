-- e2e-stack: merging
-- e2e-companions: 1 dungeon_mate
-- e2e-own-character: crg
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- The world node with the dungeon of a group dies. The first member goes in again before the second one logs in. The
-- second one gets out where it went in, not into the middle of the new dungeon.

local COMPANION = "Crowdcrga"
dofile("e2e/shared/kill_node.lua")

local function Eventually(condition, timeoutMs, what)
	Assert(WaitUntil(condition, timeoutMs, what), "expected: " .. what)
end

local function EnterDungeon()
	GM.Worldport(1, -17.0, 1.3, -32.0, 0)
	Eventually(function() return UnitExists(Me()) and math.abs(GetPosX(Me()) + 17) < 3 end, 30000, "the dungeon")
end

GM.Godmode(true)
Eventually(function() return FindUnitByName(COMPANION) ~= nil end, 60000, "the companion")
FindUnitByName("")
Eventually(function() return GetName(Me()) ~= "" end, 10000, "the own name")
Sleep(1000)
SendChat(GetName(Me()), "whisper", COMPANION)
Eventually(HasPendingPartyInvitation, 15000, "the invitation")
AcceptPartyInvitation()
Eventually(IsInParty, 10000, "the party")
SendChat("dungeon", "whisper", COMPANION)
EnterDungeon()
Eventually(function() return FindUnitByName(COMPANION) ~= nil end, 30000, "the companion in the same dungeon")
-- Both are saved in there.
Sleep(12000)

ExpectDisconnect()
KillNodeAtPort(GetNodePort())
Eventually(IsDisconnected, 30000, "the end of the dungeon")
Assert(Reconnect(60000), "the character should get back into the world")
Sleep(1000)
Assert(math.abs(GetPosX(Me()) + 17) > 5, "the player should be outside")
local whispers = GetWhisperCount()
EnterDungeon()
Eventually(function() return GetWhisperCount() > whispers end, 90000, "the companion's report")
Assert(GetLastWhisper():match("^outside"), "the companion should be outside, it says: " .. GetLastWhisper())

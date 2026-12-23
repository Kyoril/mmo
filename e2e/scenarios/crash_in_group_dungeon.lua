-- e2e-stack: merging
-- e2e-companions: 1 dungeon_mate
-- e2e-own-character: crg
-- e2e-timeout: 240
-- e2e-kills-server: 1
--
-- The world node with the dungeon of a group dies. The first member gets out where it went in, not into the middle of a
-- new dungeon, and goes in again before the second one logs in. The second one gets out where it went in as well.

local COMPANION = "Crowdcrga"
local CONNECTION_LOST = 3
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
local x, z = GetPosX(Me()) + 4, GetPosZ(Me())
GM.Worldport(0, x, GetPosY(Me()), z, 0)
Eventually(function() return math.abs(GetPosX(Me()) - x) < 1 end, 10000, "the place outside")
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
Assert(LastEnterWorldFailure() == CONNECTION_LOST, "the reason should be the lost connection, is " .. LastEnterWorldFailure())
Assert(Reconnect(60000), "the character should get back into the world")
Assert(math.abs(GetPosX(Me()) - x) < 1.5 and math.abs(GetPosZ(Me()) - z) < 1.5,
	"the player should stand outside at " .. x .. ", " .. z .. ", not at " .. GetPosX(Me()) .. ", " .. GetPosZ(Me()))
Sleep(1000)
local whispers = GetWhisperCount()
EnterDungeon()
Eventually(function() return GetWhisperCount() > whispers end, 90000, "the companion's report")
Assert(GetLastWhisper():match("^outside"), "the companion should be outside, it says: " .. GetLastWhisper())

-- e2e-own-character: ngm
-- e2e-companions: 1 node_gm_cheater
-- e2e-companions-gm: 0
--
-- A client talks to the world node over its own connection, so the node itself has to refuse game master
-- commands of ordinary players. The companion has an ordinary account, sends the command for money and
-- whispers how much it has. The same command works for this character, which is a game master.

local COMPANION = "Crowdngma"

Assert(IsDirect() and IsNodeConnected(), "the player should be connected to the world node itself")

local before = GetMoney()
GM.GiveMoney(77)
Assert(WaitUntil(function() return GetMoney() == before + 77 end, 10000, "own money"), "a game master may use the command")

Assert(WaitUntil(function() return FindUnitByName(COMPANION) ~= nil end, 60000, "the companion"), "the companion should be there")
FindUnitByName("")
Assert(WaitUntil(function() return GetName(Me()) ~= "" end, 10000, "own name"), "the own name should be known")
SendChat(GetName(Me()), "whisper", COMPANION)
Assert(WaitUntil(function() return GetWhisperCount() > 0 end, 30000, "an answer"), "the companion should answer")
Assert(GetLastWhisper() == "money 0", "the companion should have got nothing, it said: " .. GetLastWhisper())

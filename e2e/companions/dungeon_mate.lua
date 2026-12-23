-- Companion of scenarios/crash_in_group_dungeon.lua: invites whoever whispers a character name, enters the dungeon
-- with it and logs in again a while after both were thrown out.
local x, z = GetPosX(Me()) + 6, GetPosZ(Me())
GM.Godmode(true)
GM.Worldport(0, x, GetPosY(Me()), z, 0)
WaitUntil(function() return GetWhisperCount() > 0 end, 100000, "the name")
local partner = GetLastWhisper()
InviteToParty(partner)
WaitUntil(function() return GetWhisperCount() > 1 end, 60000, "the order")
ExpectDisconnect()
GM.Worldport(1, -17.0, 1.3, -32.0, 0)
WaitUntil(IsDisconnected, 90000, "the end of the dungeon")
Sleep(25000)
Reconnect(60000)
Sleep(1000)
local isOutside = math.abs(GetPosX(Me()) - x) < 1.5 and math.abs(GetPosZ(Me()) - z) < 1.5
SendChat((isOutside and "outside " or "wrong ") .. GetPosX(Me()) .. " " .. GetPosZ(Me()), "whisper", partner)
Sleep(5000)

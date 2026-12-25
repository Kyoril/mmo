-- Companion of scenarios/admin_operations.lua: an admin renames its character, then deletes its account.
WaitUntil(function() return GetWhisperCount() > 0 end, 60000, "the name of the partner")
local partner = GetLastWhisper()
ExpectDisconnect()
SendChat("ready", "whisper", partner)
WaitUntil(IsDisconnected, 60000, "the kick for the new name")
local reason = LastKickReason()

-- Its old name is free now, so it makes a second character with it.
Reconnect(60000)
ExpectDisconnect()
SendChat(reason, "whisper", partner)
WaitUntil(IsDisconnected, 60000, "the kick for the deletion of the account")

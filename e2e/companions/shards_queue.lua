-- Companion of scenarios/shards_login_queue.lua: whispers "here" to whoever sends its own name, and
-- logs out when told to leave.
local handled = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		local message = GetLastWhisper()
		if message == "leave" then
			return
		end
		SendChat("here", "whisper", message)
	end
	Sleep(200)
end

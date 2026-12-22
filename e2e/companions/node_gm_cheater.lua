-- Companion of scenarios/node_gm_command_refused.lua: tries to give itself money, and whispers how much it
-- has to whoever sends its own name.
local handled = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		local asker = GetLastWhisper()
		local before = GetMoney()
		GM.GiveMoney(5000)
		Sleep(3000)
		SendChat("money " .. (GetMoney() - before), "whisper", asker)
	end
	Sleep(200)
end

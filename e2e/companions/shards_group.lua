-- Companion of scenarios/shards_group_joins.lua: invites whoever whispers a character name to it.
GM.Godmode(true)
local handled = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		InviteToParty(GetLastWhisper())
	end
	Sleep(200)
end

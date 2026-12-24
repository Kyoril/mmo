-- Companion of scenarios/shards_group_joins.lua: invites whoever whispers a character name to it,
-- and answers in party chat.
GM.Godmode(true)
local handled = 0
local answered = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		InviteToParty(GetLastWhisper())
	end
	if GetPartyChatCount() > answered then
		answered = GetPartyChatCount()
		if GetLastPartyChat():sub(1, 7) ~= "I hear " then
			SendChat("I hear " .. GetLastPartyChat(), "party")
		end
	end
	Sleep(200)
end

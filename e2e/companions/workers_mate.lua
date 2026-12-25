-- Companion of scenarios/workers_social.lua and worker_lost.lua, on the other worker. Does what it is told by whisper:
--   answer <name>   whispers "from <own realm port>" to that player
--   invite <name>   invites that player to a group
--   guild           waits for an invitation to a guild, accepts it and says "hello" there
--   watch <name>    waits until that group member is offline and online again, then whispers "gone and back" to it
--   quit            leaves the game
GM.Godmode(true)
local handled = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		local command, argument = GetLastWhisper():match("^(%l+)%s*(.*)$")
		if command == "answer" then
			SendChat("from " .. GetRealmPort(), "whisper", argument)
		elseif command == "invite" then
			InviteToParty(argument)
		elseif command == "guild" then
			if WaitUntil(HasGuildInvitation, 10000, "an invitation to a guild") then
				GuildAccept()
				Sleep(500)
				SendChat("hello", "guild")
			end
		elseif command == "watch" then
			if WaitUntil(function() return not IsPartyMemberOnline(argument) end, 30000, "the group member offline")
				and WaitUntil(function() return IsPartyMemberOnline(argument) end, 60000, "the group member online again") then
				SendChat("gone and back", "whisper", argument)
			end
		elseif command == "quit" then
			return
		end
	end
	Sleep(50)
end

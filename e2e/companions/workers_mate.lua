-- Companion of scenarios/workers_social.lua, on the other worker. Does what it is told by whisper:
--   answer <name>   whispers "from <own realm port>" to that player
--   invite <name>   invites that player to a group
--   guild           waits for an invitation to a guild, accepts it and says "hello" there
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
		elseif command == "quit" then
			return
		end
	end
	Sleep(50)
end

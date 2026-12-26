-- Companion of scenarios/workers_social.lua, worker_lost.lua, hub_away.lua and hub_returns.lua, on the
-- other worker. Does what it is told by whisper or in the group:
--   answer <name>   whispers "from <own realm port>" to that player
--   invite <name>   invites that player to a group
--   guild           waits for an invitation to a guild, accepts it and says "hello" there
--   watch <name>    waits until that group member is offline and online again, then whispers "gone and back" to it
--   step            walks six meters and says "stepped" in the group
--   quit            leaves the game
GM.Godmode(true)
local whispers, partyChats = 0, 0
while true do
	local message
	if GetWhisperCount() > whispers then
		whispers = GetWhisperCount()
		message = GetLastWhisper()
	elseif GetPartyChatCount() > partyChats then
		partyChats = GetPartyChatCount()
		message = GetLastPartyChat()
	end
	if message then
		local command, argument = message:match("^(%l+)%s*(.*)$")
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
		elseif command == "step" then
			MoveTo(GetPosX(Me()) + 6, GetPosY(Me()), GetPosZ(Me()), 15000)
			SendChat("stepped", "party")
		elseif command == "quit" then
			return
		end
	end
	Sleep(50)
end

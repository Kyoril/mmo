-- Companion of the seamless_* scenarios. Does what it is told by whisper:
--   goto <shard id>   goes to that shard
--   accept            accepts the next invitation
--   leave             leaves the party
--   count             answers "<seamless changes> <loading screens>"
--   mail <money>      sends money to whoever asked last for an invitation
--   <name>            invites that character
GM.Godmode(true)
local handled = 0
local name = ""
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		local message = GetLastWhisper()
		local command, argument = message:match("^(%l+)%s*(.*)$")
		if command == "goto" then
			GM.GotoShard(argument)
		elseif command == "accept" then
			WaitUntil(HasPendingPartyInvitation, 20000, "an invitation")
			AcceptPartyInvitation()
		elseif command == "leave" then
			LeaveParty()
		elseif command == "count" then
			SendChat(GetShardChanges() .. " " .. GetLoadingScreens(), "whisper", argument)
		elseif command == "mail" then
			local money, recipient = argument:match("^(%d+) (%a+)$")
			GM.GiveMoney(money + 1000)
			local mailbox = GM.CreateObject(11)
			UseObject(mailbox)
			Sleep(500)
			SendMail(recipient, tonumber(money))
			Sleep(500)
			GM.DestroyObject(mailbox)
		else
			InviteToParty(message)
		end
	end
	Sleep(50)
end

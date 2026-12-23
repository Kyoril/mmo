-- Companion of the seamless_* scenarios. Does what it is told by whisper:
--   goto <shard id>   goes to that shard
--   accept            accepts the next invitation
--   leave             leaves the party
--   count             answers "<seamless changes> <loading screens>"
--   mail <money>      sends money to whoever asked last for an invitation
--   trade             accepts the next trade and offers a silver
--   fall <height>     falls from that height
--   die               dies
--   switch            leaves the closing shard now
--   quit              leaves the game
--   <name>            invites that character
dofile("e2e/shared/falling.lua")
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
		elseif command == "trade" then
			WaitUntil(HasTradeInvite, 20000, "a trade")
			AcceptTradeInvite()
			WaitUntil(IsTrading, 5000, "the trade")
			GM.GiveMoney(100)
			Sleep(300)
			OfferMoney(100)
		elseif command == "fall" then
			FallFrom(tonumber(argument))
		elseif command == "die" then
			GM.Godmode(false)
			TargetUnit(Me())
			GM.DamageTarget(100000)
		elseif command == "switch" then
			SwitchWorldNow()
		elseif command == "quit" then
			return
		else
			InviteToParty(message)
		end
	end
	Sleep(50)
end

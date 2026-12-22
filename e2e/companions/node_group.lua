-- Companion of scenarios/node_group_enters_dungeon.lua: goes to the dungeon and back on command, and
-- invites whoever whispers a character name.
GM.Godmode(true)
local homeX, homeY, homeZ = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())
local handled = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		local message = GetLastWhisper()
		if message == "dungeon" then
			GM.Worldport(1, -17.0, 1.3, -32.0, 0)
		elseif message == "back" then
			GM.Worldport(0, homeX, homeY, homeZ, 0)
		else
			InviteToParty(message)
		end
	end
	Sleep(50)
end

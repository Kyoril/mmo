-- Companion of scenarios/hollow_choir_one_key.lua: a player without the key. Invites whoever whispers a character
-- name; "enter" takes it to the hall of the Hollow Choir, "lock" makes it try the lock, "room" sends it through the
-- open door on foot.
local HALL, ROOM = { -4.5, 1.1, 3.0 }, { -6.0, 1.1, 10.0 }
GM.Godmode(true)
local handled = 0
while true do
	if GetWhisperCount() > handled then
		handled = GetWhisperCount()
		local message = GetLastWhisper()
		if message == "enter" then
			GM.Worldport(1, HALL[1], HALL[2], HALL[3], 0)
			Sleep(4000)
			GM.Godmode(true)
		elseif message == "lock" then
			CastSpellOnObject(39, FindNearestObjectByEntry(58, HALL[1], HALL[2], HALL[3]))
		elseif message == "room" then
			MoveTo(ROOM[1], ROOM[2], ROOM[3], 15000)
		else
			InviteToParty(message)
		end
	end
	Sleep(100)
end

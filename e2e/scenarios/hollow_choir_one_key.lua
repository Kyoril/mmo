-- e2e-own-character: hck
-- e2e-companions: 1 choir_without_key
-- e2e-timeout: 420
--
-- One key opens the scriptorium for the whole group: a player without the key quest (130) gets nowhere at the lock
-- even after Cantor Veyr is dead, one with it opens the door, and both walk in. Each use of the lock is answered
-- by a line in the chat of everybody in the instance.

local Book = dofile(debug.getinfo(1, "S").source:match("^@(.*[/\\])") .. "../shared/fourth_book.lua")
local COMPANION, OPEN = "Crowdhcka", 39
local DOOR, LOCK = 57, 58
local HALL = { -4.5, 1.1, 3.0 }

local function Port(x, y, z)
	GM.Worldport(1, x, y, z, 0)
	Assert(WaitUntil(function() return math.abs(GetPosX(Me()) - x) < 3 and math.abs(GetPosZ(Me()) - z) < 3 end, 30000, "arrived"),
		"the worldport inside the Hollow Choir should land")
	Sleep(1500)
	GM.Godmode(true)
end

local function Tell(what)
	SendChat(what, "whisper", COMPANION)
end

local function DoorState()
	return GetObjectState(FindNearestObjectByEntry(DOOR, HALL[1], HALL[2], HALL[3]))
end

GM.Godmode(true)
Book.EarnKey()
Book.ToField()
Assert(WaitUntil(function() return FindUnitByName(COMPANION) ~= nil end, 60000, "the companion"), "the companion should be there")
FindUnitByName("")
Assert(WaitUntil(function() return GetName(Me()) ~= "" end, 10000, "own name"), "the own name should be known")
Tell(GetName(Me()))
Assert(WaitUntil(HasPendingPartyInvitation, 15000, "invitation"), "the companion should invite")
AcceptPartyInvitation()
Assert(WaitUntil(IsInParty, 10000, "party"), "there should be a party")

-- Veyr first, then the hall, unseen.
GM.Invisible(true)
Port(-91.0, 5.7, -6.0)
local veyr
Assert(WaitUntil(function() veyr = FindUnitByEntry(Book.VEYR); return veyr ~= nil end, 30000, "Veyr visible"), "Veyr should be spawned")
TargetUnit(veyr)
GM.KillTarget()
Assert(WaitUntil(function() return not IsAlive(veyr) end, 15000, "Veyr dies"), "Veyr should die")
Port(HALL[1], HALL[2], HALL[3])
for _, entry in ipairs({ 82, 83, 92, 93, 94, 95 }) do
	for _ = 1, 8 do
		local unit = FindNearestUnitByEntry(entry, HALL[1], HALL[2], HALL[3])
		if not unit or GetDistance(Me(), unit) > 45 then
			break
		end
		TargetUnit(unit)
		GM.KillTarget()
		Assert(WaitUntil(function() return not IsAlive(unit) end, 10000, "hall cleared"), "a creature of the hall should die")
	end
end
GM.Invisible(false)

Tell("enter")
local friend
Assert(WaitUntil(function() friend = FindUnitByName(COMPANION); return friend ~= nil end, 30000, "together"), "both should be in the same instance")
Sleep(5000)
Tell("lock")
Assert(WaitUntil(function() return GetLastSystemMessage() == "The lock is out of tune." end, 15000, "the lock refuses"),
	"the lock should say that it refuses, the last line was '" .. GetLastSystemMessage() .. "'")
Assert(DoorState() == 0, "the lock should refuse a player without the key")
Assert(CastSpellOnObject(OPEN, FindNearestObjectByEntry(LOCK, HALL[1], HALL[2], HALL[3])), "the lock should be usable")
Assert(WaitUntil(function() return DoorState() == 1 end, 9000, "door opens"), "the key should open the door")
Assert(WaitUntil(function() return GetLastSystemMessage() == "The key sings. The lock answers, and the door swings open." end, 5000, "the lock answers"),
	"the lock should say that it opens, the last line was '" .. GetLastSystemMessage() .. "'")
Tell("room")
Assert(WaitUntil(function() return GetPosZ(friend) > 8.5 end, 20000, "the companion walks in"),
	"the player without a key should walk through the open door, stands at z " .. GetPosZ(friend))

LeaveParty()
Book.ToField()
GM.Godmode(false)
Assert(IsAlive(Me()), "the character should survive the scenario")

-- e2e-own-character: hcw
-- e2e-timeout: 150
--
-- One full kill of Prior Wystan, the optional boss of the Hollow Choir: the book calls him, the door
-- falls shut, his scribes rise and leave with him, and he leaves one rare. It needs a real server
-- because no unit test can execute an encounter's triggers. The data of every rule is held by
-- tools/tests/test_hollow_choir_scriptorium.py; e2e/playtests/hollow_choir_wystan.lua plays the lock,
-- all pages, a reset and the attempts to pull him out of the room.

local WYSTAN, SCRIBE = 225, 226
local DOOR, BOOK, OPEN = 57, 59, 39
local HALL = { -4.5, 1.1, 3.0 }
local DESK = { -7.0, 1.1, 25.2 }
local LECTERN = { -8.2, 1.4, 28.2 }

local function Port(place)
	GM.Worldport(1, place[1], place[2], place[3], 0)
	Assert(WaitUntil(function()
		return math.abs(GetPosX(Me()) - place[1]) < 3 and math.abs(GetPosZ(Me()) - place[3]) < 3
	end, 30000, "arrived"), "the worldport inside the Hollow Choir should land")
	Sleep(1500)
	-- Godmode does not survive a map change.
	GM.Godmode(true)
end

local function Thing(entry, place, label)
	local guid = nil
	Assert(WaitUntil(function() guid = FindNearestObjectByEntry(entry, place[1], place[2], place[3]); return guid ~= nil end,
		15000, label .. " visible"), "the " .. label .. " should be there")
	return guid
end

local function DoorState()
	return GetObjectState(Thing(DOOR, HALL, "scriptorium door"))
end

local function Living(entry, place)
	return FindNearestUnitByEntry(entry, place[1], place[2], place[3])
end

-- Below the given share of his health, in one hit.
local function DamageBelow(wystan, percent)
	TargetUnit(wystan)
	GM.DamageTarget(GetHealth(wystan) - math.floor(GetMaxHealth(wystan) * (percent - 1) / 100))
	Assert(WaitUntil(function() return GetHealth(wystan) * 100 < GetMaxHealth(wystan) * percent end, 5000, "health drops"),
		"Wystan should be below " .. percent .. " %")
end

local function Scribes()
	return CountUnitsByEntry(SCRIBE)
end

GM.Godmode(true)
Port(DESK)
Assert(Living(WYSTAN, LECTERN) == nil, "nobody should stand at the lectern before the page is turned")
Assert(CastSpellOnObject(OPEN, Thing(BOOK, LECTERN, "fourth book")), "the book should be usable")
Assert(WaitUntil(function() return LastCastResult() == "ok" end, 9000, "page turned"), "turning the page should succeed: " .. LastCastResult())
local wystan = nil
Assert(WaitUntil(function() wystan = Living(WYSTAN, LECTERN); return wystan ~= nil and GetHealth(wystan) > 0 end, 10000, "Wystan appears"),
	"Wystan should appear after the page is turned")

TargetUnit(wystan)
FaceUnit(wystan)
StartAttack(wystan)
GM.DamageTarget(1)
Assert(WaitUntil(function() return DoorState() == 0 end, 12000, "door shuts"), "the door should fall shut during the fight")

DamageBelow(wystan, 65)
Assert(WaitUntil(function() return Scribes() == 2 end, 10000, "scribes rise"), "two scribes should rise at 65 %, there are " .. Scribes())
DamageBelow(wystan, 30)
Assert(WaitUntil(function() return Scribes() == 4 end, 10000, "more scribes"), "two more scribes should rise at 30 %, there are " .. Scribes())
TargetUnit(wystan)
GM.DamageTarget(GetHealth(wystan) + 100)
Assert(WaitUntil(function() return not IsAlive(wystan) end, 15000, "Wystan dies"), "Wystan's killing blow should land")
StopAttack()
Assert(WaitUntil(function() return DoorState() == 1 end, 5000, "door opens"), "Wystan's death should open the door")
Assert(WaitUntil(function() return Scribes() == 0 end, 10000, "scribes gone"), "the scribes should not outlive Wystan")

-- One rare for the kill, never two and never none.
LootUnit(wystan)
Sleep(800)
for slot = 0, 5 do
	TakeLootItem(slot)
end
Sleep(800)
ReleaseLoot(wystan)
local rares = 0
for item = 282, 287 do
	rares = rares + GetItemCount(item)
end
Assert(rares == 1, "Wystan should leave exactly one rare item, there are " .. rares)

GM.Godmode(false)
Log("Wystan ok")

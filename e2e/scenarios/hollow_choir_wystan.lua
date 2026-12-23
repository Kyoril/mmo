-- e2e-own-character: hcw
-- e2e-timeout: 540
--
-- The scriptorium of the Hollow Choir (map 1) and its optional boss, Prior Wystan:
--
--   Lock    * refuses without the key quest (130), refuses while Cantor Veyr lives, then opens for good.
--   Book    * the page is turned once; Wystan stands at the lectern three seconds later, not sooner.
--   Wystan  * the door falls shut five seconds into the fight and opens on reset and on death,
--           * he stays at the lectern until then: pulled from the doorway, he does not follow into the hall,
--           * Written Name (276) comes about twice as often while a scribe writes,
--           * the page of the instance (variable 2014) adds one ability of the boss who wrote it,
--           * scribes rise at 65 % and 30 %, write instead of fighting, and leave with a reset,
--             even if the next fight begins at once.
--   Loot    * exactly one of his six rare items.
--
-- Godmode keeps the level-1 test character alive; GM.DamageTarget walks the thresholds.

local Book = dofile(debug.getinfo(1, "S").source:match("^@(.*[/\\])") .. "../shared/fourth_book.lua")
local WYSTAN, SCRIBE, VEYR = 225, 226, 88
local DOOR, LOCK, BOOK = 57, 58, 59
local OPEN, WRITTEN_NAME, READING_ALOUD, COPYING, LAST_STROKE = 39, 276, 278, 279, 280
local PAGE = 2014
local PAGE_ABILITIES = { { 253, "Guttering Candle" }, { 258, "Silent Place" }, { 260, "Dissonance" } }

local SPAWN_MAP, SPAWN_X, SPAWN_Y, SPAWN_Z = 0, 292.267, 5.33, 552.571
local HALL = { -4.5, 1.1, 3.0 }
local DESK = { -7.0, 1.1, 25.2 }
local LECTERN = { -8.2, 1.4, 28.2 }
local DOORWAY = { -6.0, 1.1, 8.0 }
-- the far end of the entrance hall: Wystan cannot follow through the closed door
local AWAY = { -40.0, 1.1, 0.0 }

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

-- The undead of the entrance hall would interrupt the use of the lock.
local function ClearHall()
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
end

local function DoorState()
	return GetObjectState(Thing(DOOR, HALL, "scriptorium door"))
end

local function UseLock(expected, why)
	Port(HALL)
	Assert(CastSpellOnObject(OPEN, Thing(LOCK, HALL, "lock")), "the lock should be usable")
	Sleep(6500)
	Assert(LastCastResult() == "ok", why .. ": using the lock should succeed, result: " .. LastCastResult())
	Assert(DoorState() == expected, why .. ": the door should be in state " .. expected .. ", is " .. DoorState())
end

local function Living(entry, place)
	return FindNearestUnitByEntry(entry, place[1], place[2], place[3])
end

-- The first hit comes from the GM command: our own swings may miss until the door is shut.
local function Pull(wystan)
	TargetUnit(wystan)
	FaceUnit(wystan)
	StartAttack(wystan)
	GM.DamageTarget(1)
	Assert(WaitUntil(function() return GetHealth(wystan) < GetMaxHealth(wystan) end, 15000, "Wystan fights"),
		"the fight should begin")
	Assert(DoorState() == 1, "the door should still be open when the fight begins")
	Assert(WaitUntil(function() return DoorState() == 0 end, 9000, "door shuts"), "the door should fall shut during the fight")
end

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

-- The lock.
Port(HALL)
ClearHall()
UseLock(0, "without the key quest")
Book.EarnKey()
Port(HALL)
ClearHall()
UseLock(0, "while Veyr lives")

-- Unseen, so that nothing from the apse follows us back to the lock.
GM.Invisible(true)
Port({ -91.0, 5.7, -6.0 })
local veyr = nil
Assert(WaitUntil(function() veyr = FindUnitByEntry(VEYR); return veyr ~= nil end, 30000, "Veyr visible"), "Veyr should be spawned")
TargetUnit(veyr)
GM.KillTarget()
Assert(WaitUntil(function() return not IsAlive(veyr) end, 15000, "Veyr dies"), "Veyr should die")
UseLock(1, "with the key and Veyr silenced")
UseLock(1, "a second time")
GM.Invisible(false)
Log("the lock refused twice and opened for good")

-- The book.
Port(DESK)
Assert(Living(WYSTAN, LECTERN) == nil, "nobody should stand at the lectern before the page is turned")
Assert(CastSpellOnObject(OPEN, Thing(BOOK, LECTERN, "fourth book")), "the book should be usable")
Assert(WaitUntil(function() return LastCastResult() == "ok" end, 9000, "page turned"), "turning the page should succeed: " .. LastCastResult())
Sleep(2000)
Assert(Living(WYSTAN, LECTERN) == nil, "Wystan should give the group a moment")
local wystan = nil
Assert(WaitUntil(function() wystan = Living(WYSTAN, LECTERN); return wystan ~= nil end, 5000, "Wystan appears"),
	"Wystan should appear about three seconds after the page is turned")
Assert(WaitUntil(function() return GetHealth(wystan) > 0 end, 10000, "health arrives"), "Wystan's health never replicated")
Log("Wystan appeared with " .. GetMaxHealth(wystan) .. " health")

-- First attempt: his rotation, every page's ability, the first scribes.
Pull(wystan)
for page, ability in ipairs(PAGE_ABILITIES) do
	GM.SetInstanceVariable(PAGE, page)
	local before = SpellGoCount(wystan, ability[1])
	Assert(WaitUntil(function() FaceUnit(wystan); return SpellGoCount(wystan, ability[1]) > before end, 26000, ability[2]),
		"page " .. page .. " should add " .. ability[2])
	for other, foreign in ipairs(PAGE_ABILITIES) do
		Assert(other <= page or SpellGoCount(wystan, foreign[1]) == 0, "page " .. page .. " should not add " .. foreign[2])
	end
end
-- The three pages can come within the first twenty seconds, his own abilities take longer.
Assert(WaitUntil(function() FaceUnit(wystan); return SpellGoCount(wystan, WRITTEN_NAME) >= 2 end, 32000, "second name"),
	"Written Name should come back")
Assert(WaitUntil(function() FaceUnit(wystan); return SpellGoCount(wystan, READING_ALOUD) >= 1 end, 26000, "reads aloud"),
	"Wystan should read aloud")
Assert(Scribes() == 0, "no scribe should write above 65 %")

DamageBelow(wystan, 65)
Assert(WaitUntil(function() return Scribes() == 2 end, 10000, "scribes rise"), "two scribes should rise at 65 %, there are " .. Scribes())
local scribe = Living(SCRIBE, LECTERN)
Assert(WaitUntil(function() return HasAura(scribe, COPYING) end, 5000, "scribe writes"), "a scribe should write")
local x, z, names, swings = GetPosX(scribe), GetPosZ(scribe), SpellGoCount(wystan, WRITTEN_NAME), MeleeSwingCount(Me())
Assert(WaitUntil(function() FaceUnit(wystan); return SpellGoCount(wystan, WRITTEN_NAME) >= names + 2 end, 17000, "quick names"),
	"Written Name should come twice as often beside a scribe")
Assert(GetPosX(scribe) == x and GetPosZ(scribe) == z, "a scribe should stay at the desk")
Log("swings against us with scribes around: " .. (MeleeSwingCount(Me()) - swings))

-- The group gives up: door open, scribes gone, Wystan back at the lectern with full health.
StopAttack()
Port(AWAY)
Port(HALL)
Assert(WaitUntil(function() return DoorState() == 1 end, 40000, "door opens on reset"), "the door should open when the group fails")
-- Unseen before he is back at the lectern: the door is open, and he would attack us again. The scribes look only every
-- three seconds whether the fight is over; what a new one that soon does to them has its own step below.
GM.Invisible(true)
Assert(WaitUntil(function() return Scribes() == 0 end, 10000, "scribes leave"), "the scribes should leave after a reset")
Log("the first attempt was reset")

-- An attacker who vanishes at once: he gives up in the very moment he is held at the lectern, and must still
-- answer the next one. We are still unseen.
Port(DOORWAY)
Assert(WaitUntil(function() wystan = Living(WYSTAN, LECTERN); return wystan ~= nil and GetHealth(wystan) >= GetMaxHealth(wystan) end,
	30000, "Wystan is back"), "Wystan should be back at the lectern with full health")
local strokes = SpellGoCount(wystan, LAST_STROKE)
TargetUnit(wystan)
GM.DamageTarget(50)
Assert(WaitUntil(function() return SpellGoCount(wystan, LAST_STROKE) > strokes end, 5000, "he looks up"), "the hit should start the fight")
Sleep(7000)
Assert(DoorState() == 1, "nobody is left to fight, the door should stay open")

-- Somebody he sees in the doorway steps back into the hall: the fight stays in the room, and it ends there
-- because he cannot come out.
strokes = SpellGoCount(wystan, LAST_STROKE)
GM.Invisible(false)
-- He notices movement, not somebody who stands still.
MoveTo(DOORWAY[1], DOORWAY[2], DOORWAY[3] + 2, 4000)
Assert(WaitUntil(function() return SpellGoCount(wystan, LAST_STROKE) > strokes end, 5000, "he sees us"),
	"Wystan should attack somebody who stands in the doorway")
MoveTo(HALL[1], HALL[2], HALL[3], 5000)
Assert(WaitUntil(function() return DoorState() == 0 end, 9000, "door shuts before him"), "the door should fall shut")
Assert(GetPosZ(wystan) > 20, "Wystan should still be at the lectern when the door falls shut, he stands at z " .. GetPosZ(wystan))
Assert(WaitUntil(function() return DoorState() == 1 and GetHealth(wystan) >= GetMaxHealth(wystan) end, 40000, "he gives up"),
	"a fight against somebody outside should end, with the door open and Wystan healed")
Log("pulled from the doorway, he stayed in the room")

-- Second attempt, to the end. Unseen until we are ready: he attacks whoever enters now.
GM.Invisible(true)
Port(DESK)
Assert(WaitUntil(function() wystan = Living(WYSTAN, LECTERN); return wystan ~= nil and GetHealth(wystan) >= GetMaxHealth(wystan) end,
	30000, "Wystan waits"), "Wystan should wait at the lectern with full health")

-- A group that pulls again the moment he is back: the scribes of the attempt before must still leave. No group has
-- them out within the first seconds: a fight takes back the signal for the old ones after three and a half.
GM.Invisible(false)
TargetUnit(wystan)
GM.DamageTarget(50)
Sleep(4500)
DamageBelow(wystan, 65)
Assert(WaitUntil(function() return Scribes() == 2 end, 10000, "scribes of a short fight"), "two scribes should rise, there are " .. Scribes())
GM.Invisible(true)
Assert(WaitUntil(function() return GetHealth(wystan) >= GetMaxHealth(wystan) end, 30000, "a short fight ends"), "Wystan should give up")
strokes = SpellGoCount(wystan, LAST_STROKE)
Log("scribes left when the next fight begins: " .. Scribes())
GM.Invisible(false)
TargetUnit(wystan)
GM.DamageTarget(50)
Assert(WaitUntil(function() return SpellGoCount(wystan, LAST_STROKE) > strokes end, 5000, "the next fight"), "the hit should start the next fight")
Assert(WaitUntil(function() return Scribes() == 0 end, 5000, "old scribes leave"), "a new fight should not keep the scribes of the last one")
Assert(GetHealth(wystan) < GetMaxHealth(wystan), "the new fight should still go on")
GM.Invisible(true)
Assert(WaitUntil(function() return DoorState() == 1 and GetHealth(wystan) >= GetMaxHealth(wystan) end, 30000, "Wystan waits again"),
	"Wystan should wait at the lectern once more")

GM.Invisible(false)
Pull(wystan)
DamageBelow(wystan, 65)
Assert(WaitUntil(function() return Scribes() == 2 end, 10000, "scribes rise again"), "the scribes should rise again in the second attempt")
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

-- The page is turned for good.
Assert(CastSpellOnObject(OPEN, Thing(BOOK, LECTERN, "fourth book")), "the book should still lie there")
Sleep(10000)
Assert(Living(WYSTAN, LECTERN) == nil, "Wystan should not come a second time")

GM.Worldport(SPAWN_MAP, SPAWN_X, SPAWN_Y, SPAWN_Z, 0)
Assert(WaitUntil(function() return GetPosX(Me()) > 0 end, 30000, "back at the spawn point"), "player should be back at the default spawn")
GM.Godmode(false)
Assert(IsAlive(Me()), "the character should survive the scenario")

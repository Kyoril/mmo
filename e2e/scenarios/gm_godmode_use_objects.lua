-- A game master in godmode can use every world object, even one gameplay never lets a player touch:
-- the Hollow Choir's barrier (object 15) is trigger-only and locked, and opens when a boss dies.
-- Without godmode the same request must be refused, and switching godmode has to update the flags of
-- objects the client already knows.

local BARRIER = 15
local INTERACTABLE_AND_DIRECT_USE = 3
local X, Y, Z = 312, 5.33, 552

GM.Godmode(false)
GM.Worldport(0, X, Y, Z, 0)
local barrier = GM.CreateObject(BARRIER, 0)

Assert(GetObjectState(barrier) == 0, "the barrier should spawn closed")
Assert(GetObjectDynamicFlags(barrier) == 0, "the barrier should not be usable without godmode")
UseObject(barrier)
Sleep(1500)
Assert(GetObjectState(barrier) == 0, "the barrier must stay closed without godmode")

GM.Godmode(true)
Assert(WaitUntil(function() return GetObjectDynamicFlags(barrier) == INTERACTABLE_AND_DIRECT_USE end, 5000, "usable"),
	"godmode should make the known barrier usable, flags " .. GetObjectDynamicFlags(barrier))
UseObject(barrier)
Assert(WaitUntil(function() return GetObjectState(barrier) == 1 end, 5000, "opened"),
	"a game master in godmode should open the barrier")
UseObject(barrier)
Assert(WaitUntil(function() return GetObjectState(barrier) == 0 end, 5000, "closed"),
	"a second use should close the barrier again")

-- Too far away stays too far away.
GM.Worldport(0, X + 20, Y, Z, 0)
UseObject(barrier)
Sleep(1500)
Assert(GetObjectState(barrier) == 0, "godmode should not lift the use range")
GM.Worldport(0, X, Y, Z, 0)

GM.Godmode(false)
Assert(WaitUntil(function() return GetObjectDynamicFlags(barrier) == 0 end, 5000, "not usable"),
	"leaving godmode should make the barrier unusable again, flags " .. GetObjectDynamicFlags(barrier))
UseObject(barrier)
Sleep(1500)
Assert(GetObjectState(barrier) == 0, "the barrier must stay closed after leaving godmode")

GM.DestroyObject(barrier)
GM.Worldport(0, 292.267, 5.33, 552.571, 0)

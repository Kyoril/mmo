-- e2e-own-character: ash
--
-- Campfires hurt whoever stands in them. The chain under test is:
--
--   area trigger with a hazard spell -> HazardField of the world instance (server side, the client
--   reports nothing) -> the Burning spell (1450) cast on the player once per second -> 5 % of the
--   maximum health lost each time
--
-- The fire is the one in the middle of Briarwatch Camp, which is friendly ground.

local BURNING = 1450
local FIRE_X, FIRE_Y, FIRE_Z = -61.0, 0.39, 540.0

local function Burns()
	return SpellGoCount(Me(), BURNING)
end

-- Next to the fire, warm but unharmed.
GM.Worldport(0, FIRE_X + 3.0, FIRE_Y + 0.3, FIRE_Z, 0)
Sleep(2500)
GM.Heal()
Sleep(500)
Assert(Burns() == 0, "standing three metres from the fire must not burn")

-- In the flames: hurt at once, then once per second.
local maxHealth = GetMaxHealth(Me())
GM.Worldport(0, FIRE_X, FIRE_Y + 0.2, FIRE_Z, 0)
Assert(WaitUntil(function() return Burns() >= 1 end, 3000, "first burn"), "standing in the fire should burn")
local first = Burns()
Sleep(5000)
local burns = Burns() - first
Assert(burns >= 4 and burns <= 6, "expected about five burns in five seconds, got " .. burns)

local lost = maxHealth - GetHealth(Me())
Log("Lost " .. lost .. " of " .. maxHealth .. " health to " .. Burns() .. " burns")
Assert(lost >= maxHealth * 0.15, "five burns of 5 % should clearly show, lost only " .. lost)
Assert(IsAlive(Me()), "a few seconds in a campfire should not kill")

-- Out again: it stops.
GM.Worldport(0, FIRE_X + 3.0, FIRE_Y + 0.3, FIRE_Z, 0)
Sleep(1000)
local after = Burns()
Sleep(2500)
Assert(Burns() == after, "the burning must stop outside the fire")

-- An invisible game master is an observer and does not burn.
GM.Invisible(true)
Sleep(500)
GM.Worldport(0, FIRE_X, FIRE_Y + 0.2, FIRE_Z, 0)
Sleep(2500)
local whileInvisible = Burns()
GM.Worldport(0, FIRE_X + 3.0, FIRE_Y + 0.3, FIRE_Z, 0)
Sleep(500)
GM.Invisible(false)
GM.Heal()
Assert(whileInvisible == after, "an invisible game master must not burn")

Log("Campfire hazard verified")

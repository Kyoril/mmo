-- e2e-class: 1
-- e2e-own-character: st
--
-- Health is not lost by a logout while an aura raises the maximum health (Last Stand).
-- Not a unit test: realm and world server save and restore health, attribute points and auras in an order of
-- their own, and the health was cut to the maximum without the aura when it was restored too early.

local FORTITUDE = 7
local LAST_STAND = 205			-- +30 % Fortitude, 12 s
local FORTITUDE_POINTS = 5

local me = Me()

TargetUnit("0x0")
GM.LevelUp(10 - GetLevel(me))
Assert(WaitUntil(function() return GetLevel(me) == 10 and GetAvailableAttributePoints() == 120 end, 10000, "level 10"),
	"the character should have all points of level 10, has " .. GetAvailableAttributePoints())

--- Assigns points until the attribute has this many.
local function AssignUpTo(attribute, points)
	for assigned = GetAssignedAttributePoints(attribute) + 1, points do
		AddAttributePoint(attribute)
		Assert(WaitUntil(function() return GetAssignedAttributePoints(attribute) == assigned end, 10000, "a point assigned"),
			"attribute " .. attribute .. " should have " .. assigned .. " points, has " .. GetAssignedAttributePoints(attribute))
	end
end

AssignUpTo(FORTITUDE, FORTITUDE_POINTS)
local withoutAura = GetMaxHealth(me)
GM.LearnSpell(LAST_STAND)
Assert(WaitUntil(function() return HasSpell(LAST_STAND) end, 10000, "Last Stand"), "the character should know Last Stand")
CastSpell(LAST_STAND, me)
Assert(WaitUntil(function() return HasAura(me, LAST_STAND) and GetMaxHealth(me) > withoutAura end, 5000, "the aura"),
	"Last Stand should raise the maximum health of " .. withoutAura .. ", last cast " .. LastCastResult())
GM.Heal()
Assert(WaitUntil(function() return GetHealth(me) == GetMaxHealth(me) end, 5000, "full health"),
	"health should be full, is " .. GetHealth(me) .. " of " .. GetMaxHealth(me))
local withAura = GetMaxHealth(me)

Assert(Relogin(), "the character should come back after a logout")
me = Me()
-- Checked in the moment the maximum is there: a second later regeneration could have filled up lost health.
Assert(WaitUntil(function() return GetMaxHealth(me) == withAura end, 5000, "the maximum health after a relog"),
	"the maximum health should be " .. withAura .. " after a relog, is " .. GetMaxHealth(me))
Assert(GetHealth(me) == withAura, "health was full and should still be " .. withAura .. ", is " .. GetHealth(me))
Assert(WaitUntil(function() return HasAura(me, LAST_STAND) end, 3000, "the aura after the relog"), "Last Stand should go on after a relog")

Log("Maximum health " .. withoutAura .. ", " .. withAura .. " with Last Stand, also after a relog")

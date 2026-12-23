-- e2e-class: 1
-- e2e-own-character: st
-- e2e-timeout: 240
--
-- The class bonuses of the attribute stages work on the server. Fervor of a warrior, because it takes no luck:
-- killing an enemy gives 8 rage from 10 assigned points on and 16 instead (not in addition) from 15 on.
-- Also: health is not lost by a logout while an aura raises the maximum health (Last Stand).

local FORTITUDE, FERVOR = 7, 8
local GUARD = 4					-- a creature without a script
local LAST_STAND = 205			-- +30 % Fortitude, 12 s
local FORTITUDE_STAGE = 5
local RAGE_STAGE_2, RAGE_STAGE_3 = 8, 16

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
	Sleep(300)
end

--- Kills a fresh enemy with one blow, without fighting it, and returns the highest rage seen afterwards. Rage
--- drains out of combat, so it is watched from the kill on.
local function RageOfAKill()
	Assert(WaitUntil(function() return GetPower(me) == 0 end, 30000, "no rage"), "the rage should drain, is " .. GetPower(me))
	local enemy = GM.CreateMonster(GUARD)
	Assert(enemy ~= nil, "the enemy should spawn")
	TargetUnit(enemy)
	GM.DamageTarget(GetMaxHealth(enemy) * 2)

	local rage = 0
	WaitUntil(function()
		rage = math.max(rage, GetPower(me))
		return rage > 0 and not IsAlive(enemy)
	end, 2000, "rage of the kill")
	Assert(not IsAlive(enemy), "the enemy should be dead")
	for _ = 1, 5 do
		Sleep(50)
		rage = math.max(rage, GetPower(me))
	end
	TargetUnit("0x0")
	GM.DestroyMonster(enemy)
	return rage
end

AssignUpTo(FERVOR, 9)
local rage = RageOfAKill()
Assert(rage == 0, "a kill should give no rage below 10 points in Fervor, got " .. rage)

AssignUpTo(FERVOR, 10)
rage = RageOfAKill()
Assert(rage == RAGE_STAGE_2, "a kill should give " .. RAGE_STAGE_2 .. " rage with 10 points in Fervor, got " .. rage)

AssignUpTo(FERVOR, 15)
rage = RageOfAKill()
Assert(rage == RAGE_STAGE_3, "a kill should give " .. RAGE_STAGE_3 .. " rage with 15 points in Fervor, got " .. rage)

-- ---------------------------------------------------------------------------------------------
-- A logout while an aura raises the maximum health
-- ---------------------------------------------------------------------------------------------

AssignUpTo(FORTITUDE, FORTITUDE_STAGE)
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

Assert(WaitUntil(function() return not HasAura(me, LAST_STAND) end, 15000, "the end of the aura"), "Last Stand should run out")
Sleep(300)
Assert(GetMaxHealth(me) == withoutAura, "the maximum health should be " .. withoutAura .. " again, is " .. GetMaxHealth(me))

Log("Class bonus verified: " .. RAGE_STAGE_2 .. " and " .. RAGE_STAGE_3 .. " rage per kill. Maximum health "
	.. withoutAura .. ", " .. withAura .. " with Last Stand, also after a relog")

-- e2e-class: 3
-- e2e-own-character: at
-- e2e-timeout: 240
--
-- Regression: data-driven attributes. Attribute points earned by levelling are spent on an
-- attribute by id, which raises that attribute's replicated value and lowers the unspent points.
-- Attribute ids are game data (data/editor/data/attributes.data). Also: a point in Might raises
-- attack power, and damage over time can crit (an acolyte, for Corrupting Touch).

local MIGHT, FORTITUDE = 5, 7
local UNDEFINED_ATTRIBUTE = 0	-- one of the free slots of the former attributes
local TRAINING_DUMMY = 40
local CORRUPTING_TOUCH = 24
local BRITTLE = 1015			-- the target is 50 percentage points more likely to be critically hit, 5 s

local me = Me()

-- Wait for the level itself: the attribute fields of the level up arrive with it, and reading
-- fortitude before that would race the level up's own fortitude gain.
local levelBefore = GetLevel(me)
GM.LevelUp(3)
Assert(WaitUntil(function() return GetLevel(me) == levelBefore + 3 end, 10000, "level rises"),
	"level should rise by 3 from " .. levelBefore .. ", got " .. tostring(GetLevel(me)))
Sleep(500)
Assert(GetAvailableAttributePoints() > 0,
	"levelling up should grant attribute points, have " .. tostring(GetAvailableAttributePoints()))

local pointsBefore = GetAvailableAttributePoints()
local fortitudeBefore = GetAttribute(me, FORTITUDE)
Assert(fortitudeBefore > 0, "fortitude should be replicated, got " .. tostring(fortitudeBefore))

AddAttributePoint(FORTITUDE)
Assert(WaitUntil(function() return GetAttribute(me, FORTITUDE) == fortitudeBefore + 1 end, 10000, "fortitude rises"),
	"spending a point should raise fortitude from " .. fortitudeBefore .. ", got " .. tostring(GetAttribute(me, FORTITUDE)))
Assert(GetAvailableAttributePoints() < pointsBefore,
	"spending a point should lower the unspent points from " .. pointsBefore .. ", got " .. tostring(GetAvailableAttributePoints()))

-- The attribute slot exists on the wire but no attribute is defined there: the server must ignore it
local pointsAfterSpend = GetAvailableAttributePoints()
AddAttributePoint(UNDEFINED_ATTRIBUTE)
Sleep(1000)
Assert(GetAvailableAttributePoints() == pointsAfterSpend,
	"points spent on an undefined attribute must be rejected, unspent went " .. pointsAfterSpend .. " -> " .. tostring(GetAvailableAttributePoints()))

-- A point in Might reaches the value it feeds
local attackPowerBefore = GetAttackPower(me)
local mightBefore = GetAttribute(me, MIGHT)
AddAttributePoint(MIGHT)
Assert(WaitUntil(function() return GetAttribute(me, MIGHT) == mightBefore + 1 end, 10000, "might rises"),
	"spending a point should raise might from " .. mightBefore .. ", got " .. tostring(GetAttribute(me, MIGHT)))
Assert(WaitUntil(function() return GetAttackPower(me) > attackPowerBefore end, 10000, "attack power rises"),
	"a point in might should raise attack power from " .. attackPowerBefore .. ", got " .. tostring(GetAttackPower(me)))

-- Spending is saved per attribute id (character_class_attributes) together with the attribute
-- layout it was made under, and must come back unchanged after logging in again.
local fortitudeSpent = GetAttribute(me, FORTITUDE)
local pointsSpent = GetAvailableAttributePoints()
-- Reconnect expects a dropped session: displace this one with a second login first.
ExpectDisconnect()
Assert(LoginElsewhere(15000), "second login should be accepted")
Assert(WaitUntil(function() return IsDisconnected() end, 15000, "session displaced"), "first session should be kicked")
Assert(Reconnect(30000), "should log back into the world")
me = Me()
Assert(WaitUntil(function() return GetAttribute(me, FORTITUDE) == fortitudeSpent end, 10000, "fortitude persisted"),
	"spent fortitude should survive a relog: " .. fortitudeSpent .. ", got " .. tostring(GetAttribute(me, FORTITUDE)))
Assert(GetAvailableAttributePoints() == pointsSpent,
	"unspent points should survive a relog: " .. pointsSpent .. ", got " .. tostring(GetAvailableAttributePoints()))

Log("Attribute points verified: fortitude " .. fortitudeBefore .. " -> " .. GetAttribute(me, FORTITUDE)
	.. ", attack power " .. attackPowerBefore .. " -> " .. GetAttackPower(me)
	.. ", unspent " .. pointsBefore .. " -> " .. GetAvailableAttributePoints())

-- Damage over time can crit. Brittle is kept on the dummy, so every tick crits with a chance of more
-- than 50 %: that none of 15 ticks does is a chance of 1 in 30000.
for _, spellId in ipairs({ CORRUPTING_TOUCH, BRITTLE }) do
	GM.LearnSpell(spellId)
	Assert(WaitUntil(function() return HasSpell(spellId) end, 10000, "spell " .. spellId .. " learned"),
		"the character should know spell " .. spellId)
end

local x, y, z = GetPosX(me), GetPosY(me), GetPosZ(me)
local dummy = GM.CreateMonster(TRAINING_DUMMY)
Assert(dummy ~= nil, "the training dummy should spawn")
GM.Worldport(0, x + 10, y, z, 0)

--- Casts a spell at the dummy with fresh cooldowns and full mana.
local function Cast(spellId)
	-- With the dummy selected the GM commands would apply to it, not to the character.
	TargetUnit("0x0")
	GM.ResetCooldowns()
	GM.RestorePower()
	TargetUnit(dummy)
	CastSpell(spellId, dummy)
	WaitUntil(function()
		local result = LastCastResult()
		return result == "ok" or result:find("failed") ~= nil
	end, 5000, "cast " .. spellId .. " resolves")
end

-- A spell that never ticks has to fail below and not in the timeout of the scenario.
local deadline = os.time() + 90
while GetPeriodicCrits(dummy, CORRUPTING_TOUCH) == 0 and PeriodicTickCount(dummy, CORRUPTING_TOUCH) < 15 and os.time() < deadline do
	if not HasAura(dummy, CORRUPTING_TOUCH) then
		Cast(CORRUPTING_TOUCH)
	end
	Cast(BRITTLE)
	Sleep(1500)
end
Log("Corrupting Touch: " .. GetPeriodicCrits(dummy, CORRUPTING_TOUCH) .. " critical of "
	.. PeriodicTickCount(dummy, CORRUPTING_TOUCH) .. " ticks")
Assert(GetPeriodicCrits(dummy, CORRUPTING_TOUCH) > 0, "a tick of Corrupting Touch should crit, "
	.. PeriodicTickCount(dummy, CORRUPTING_TOUCH) .. " ticks, last cast " .. LastCastResult())
GM.DestroyMonster(dummy)

-- e2e-own-character: scs
--
-- The way of a spell from the client's request to what the client sees: a buff on the caster (instant, aura,
-- mana) and a damage spell with a cast time on a target.
--
-- Uses: Frost Armor (spell 6), Fireball (spell 4, 1.5 s cast), Training Dummy (creature 40). Own character: the
-- buff must not be there yet.

local FROST_ARMOR = 6
local FIREBALL = 4
local TRAINING_DUMMY = 40

local me = Me()

GM.LearnSpell(FROST_ARMOR)
GM.LearnSpell(FIREBALL)
Assert(WaitUntil(function() return HasSpell(FROST_ARMOR) and HasSpell(FIREBALL) end, 10000, "spells learned"),
	"player should know both spells after GM.LearnSpell")

local function Cast(spellId, target)
	Assert(CastSpell(spellId, target), "the request to cast " .. spellId .. " should be accepted")
	Assert(WaitUntil(function()
		local result = LastCastResult()
		return result == "ok" or result:find("failed") ~= nil
	end, 10000, "cast finished"), "the cast of " .. spellId .. " should finish within 10s")
	Assert(LastCastResult() == "ok", "the cast of " .. spellId .. " should succeed, got: " .. LastCastResult())
end

Assert(not HasAura(me, FROST_ARMOR), "player should not have the Frost Armor aura yet")
local mana = GetPower(me)
Assert(mana > 0, "mage should have mana (got " .. tostring(mana) .. ")")
Cast(FROST_ARMOR, me)
Assert(WaitUntil(function() return HasAura(me, FROST_ARMOR) end, 10000, "aura applied"),
	"Frost Armor aura should be visible on the player")
Assert(WaitUntil(function() return GetPower(me) < mana end, 10000, "mana deducted"),
	"cast should consume mana (before " .. mana .. ", now " .. tostring(GetPower(me)) .. ")")

-- The monster spawns exactly at the player's position, where no spell with an in-front requirement can
-- validate. Step aside first.
local dummy = GM.CreateMonster(TRAINING_DUMMY)
local health = GetHealth(dummy)
Assert(health > 0, "training dummy should spawn alive (health " .. tostring(health) .. ")")
GM.Worldport(0, GetPosX(me) + 8, GetPosY(me), GetPosZ(me), 0)
Assert(WaitUntil(function() return GetDistance(me, dummy) > 5 end, 10000, "teleported away from dummy"),
	"player should be a few units away from the dummy after worldport")

-- Frost Armor's global cooldown must not get in the way.
TargetUnit("0x0")
GM.ResetCooldowns()
TargetUnit(dummy)
Cast(FIREBALL, dummy)
Assert(WaitUntil(function() return GetHealth(dummy) < health end, 10000, "dummy takes damage"),
	"training dummy health should drop after Fireball hit (start " .. health .. ", now " .. tostring(GetHealth(dummy)) .. ")")

GM.DestroyMonster(dummy)

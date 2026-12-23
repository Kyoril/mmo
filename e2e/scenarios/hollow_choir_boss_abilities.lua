-- e2e-own-character: hca
-- e2e-timeout: 180
--
-- Two things in the Hollow Choir boss fights that no unit test drives, shown on Sister Mereth:
--
--   * a boss in melee casts the ability its creature AI holds (Lament, 255). It silently went missing when
--     the AI took a boss for a caster, or when the melee AI never cast at all,
--   * the death of a summoned add reaches its summoner: Mourning Chorus (257) shields Mereth until the
--     last of her two choristers dies (trigger 65).
--
-- The rest of the encounters is data and held by tools/tests/test_hollow_choir_encounters_data.py;
-- hollow_choir_oswin_encounter.lua plays one of them through.

local MERETH, MOURNING_CHORISTER = 87, 90
local LAMENT, MOURNING_CHORUS = 255, 257
local SPAWN_MAP, SPAWN_X, SPAWN_Y, SPAWN_Z = 0, 292.267, 5.33, 552.571

GM.Godmode(true)
GM.Worldport(SPAWN_MAP, SPAWN_X, SPAWN_Y, SPAWN_Z, 0)
Assert(WaitUntil(function() return GetPosX(Me()) > 0 end, 30000, "at the spawn point"),
	"player should start from the default spawn")

-- The crypt below the south-west stair: land in the corridor and walk into the hall.
GM.Worldport(1, -127.0, -2.5, 10.0, 0)
Assert(WaitUntil(function() return GetPosX(Me()) < 100 end, 30000, "arrived in the crypt"),
	"the worldport into the crypt should land")

local mereth = nil
Assert(WaitUntil(function() mereth = FindUnitByEntry(MERETH); return mereth ~= nil and GetHealth(mereth) > 0 and GetHealth(mereth) >= GetMaxHealth(mereth) end,
	60000, "Mereth at full health"), "Sister Mereth should be spawned and at full health")
-- Godmode does not survive the map change.
GM.Godmode(true)
local maxHealth = GetMaxHealth(mereth)

Assert(MoveTo(GetPosX(mereth), GetPosY(mereth), GetPosZ(mereth), 25000) or GetDistance(Me(), mereth) <= 5.0,
	"should be able to walk up to Mereth")
TargetUnit(mereth)
FaceUnit(mereth)
StartAttack(mereth)
Assert(WaitUntil(function() FaceUnit(mereth); return SpellGoCount(mereth, LAMENT) >= 1 end, 30000, "Lament"),
	"Mereth should cast Lament on the player standing in melee")

local current = GetHealth(mereth)
local target = math.floor(maxHealth * 0.64)
Assert(current > target, "Mereth should still be above 65 %")
GM.DamageTarget(current - target)
Assert(WaitUntil(function() return CountUnitsByEntry(MOURNING_CHORISTER) == 2 end, 15000, "choristers rise"),
	"two choristers should rise below 65 %")
Assert(WaitUntil(function() return HasAura(mereth, MOURNING_CHORUS) end, 10000, "chorus shields"),
	"Mourning Chorus should shield Mereth while her choristers live")

-- FindUnitByEntry may hand back a corpse, so each kill also removes it.
for _ = 1, 2 do
	local chorister = FindUnitByEntry(MOURNING_CHORISTER)
	Assert(chorister ~= nil, "a chorister should be left to kill")
	TargetUnit(chorister)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(chorister) end, 10000, "chorister dies"), "the chorister should die")
	GM.DestroyMonster(chorister)
	Assert(WaitUntil(function() return not UnitExists(chorister) end, 5000, "corpse removed"), "the corpse should go")
end
Assert(WaitUntil(function() return not HasAura(mereth, MOURNING_CHORUS) end, 10000, "chorus broken"),
	"Mourning Chorus should drop with the last chorister")

-- Leave the instance so the boss resets behind us.
StopAttack()
GM.Worldport(SPAWN_MAP, SPAWN_X, SPAWN_Y, SPAWN_Z, 0)
Assert(WaitUntil(function() return GetPosX(Me()) > 0 end, 30000, "back at the spawn point"),
	"player should leave the Hollow Choir")
GM.Godmode(false)

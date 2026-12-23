-- e2e-own-character: bsc
--
-- One pass over the commands nearly every other scenario relies on, from the client's packet to the answer it
-- gets: level, money, items, a kill, auto-attack, the restore commands, godmode, the time of day and the realm
-- shutdown. Unit tests cover the rules behind them, but not the opcodes and their way through realm and node.
--
-- Own character: it must start at a low level with its own cooldowns.

local BOAR_MEAT = 1
local GUARD = 4					-- no combat script that could keep it alive
local TRAINING_DUMMY = 40
local FROST_ARMOR = 6			-- instant, triggers the global cooldown
local FIRE_BARRAGE = 150		-- channel, 45 mana, 10 s cooldown, spell level 4
local FAILED_NOT_READY = "failed:10"

-- The Hollow Choir's barrier: only triggers may open it, and it is locked.
local BARRIER = 15
local INTERACTABLE_AND_DIRECT_USE = 3

local me = Me()
local homeX, homeY, homeZ = GetPosX(me), GetPosY(me), GetPosZ(me)

local function Eventually(condition, what)
	Assert(WaitUntil(condition, 15000, what), "expected: " .. what)
end

-- ---------------------------------------------------------------------------------------------
-- Level and money
-- ---------------------------------------------------------------------------------------------

local level, maxHealth, money = GetLevel(me), GetMaxHealth(me), GetMoney()
GM.LevelUp(3)
Eventually(function() return GetLevel(me) == level + 3 end, "three more levels")
Eventually(function() return GetMaxHealth(me) > maxHealth end, "more health with the level")
GM.GiveMoney(10000)
Eventually(function() return GetMoney() == money + 10000 end, "a gold")

-- ---------------------------------------------------------------------------------------------
-- Items: grant, split, sort
-- ---------------------------------------------------------------------------------------------

local function CountStacks()
	local stacks = 0
	for i = 0, 15 do
		stacks = stacks + (GetBackpackItem(i) == BOAR_MEAT and 1 or 0)
	end
	return stacks
end

GM.ClearInventory()
Eventually(function() return GetItemCount(BOAR_MEAT) == 0 end, "an empty backpack")
GM.AddItem(BOAR_MEAT, 6)
Eventually(function() return GetItemCount(BOAR_MEAT) == 6 and GetBackpackItemCount(0) == 6 end, "six pieces of meat")
SplitBackpackItem(0, 14, 2)
Eventually(function() return GetBackpackItemCount(14) == 2 and GetBackpackItemCount(0) == 4 end, "a split stack")
SortInventory()
Eventually(function() return CountStacks() == 1 and GetItemCount(BOAR_MEAT) == 6 end, "a single stack after sorting")

-- ---------------------------------------------------------------------------------------------
-- Kill and auto-attack
-- ---------------------------------------------------------------------------------------------

local guard = GM.CreateMonster(GUARD)
Assert(IsAlive(guard), "the guard should spawn alive")
TargetUnit(guard)
GM.KillTarget()
Eventually(function() return not IsAlive(guard) end, "a dead guard")
GM.DestroyMonster(guard)

-- A monster appears on top of the character, and nothing at zero distance is in front of it.
local dummy = GM.CreateMonster(TRAINING_DUMMY)
GM.Worldport(0, homeX + 3, homeY, homeZ, 0)
local dummyHealth = GetHealth(dummy)
TargetUnit(dummy)
FaceUnit(dummy)
StartAttack(dummy)
Eventually(function() return GetHealth(dummy) < dummyHealth end, "a melee hit")
StopAttack()

-- ---------------------------------------------------------------------------------------------
-- Heal, mana and cooldowns: they act on the target, or on the own character without one
-- ---------------------------------------------------------------------------------------------

GM.LearnSpell(FROST_ARMOR)
GM.LearnSpell(FIRE_BARRAGE)
Eventually(function() return HasSpell(FROST_ARMOR) and HasSpell(FIRE_BARRAGE) end, "the spells")

TargetUnit("0x0")
GM.DamageTarget(20)
Eventually(function() return GetHealth(me) < GetMaxHealth(me) end, "damage without a target on the own character")
GM.Heal()
Eventually(function() return GetHealth(me) == GetMaxHealth(me) end, "full health")

GM.Worldport(0, homeX + 8, homeY, homeZ, 0)
Eventually(function() return GetDistance(me, dummy) > 5 end, "some distance to the dummy")
TargetUnit(dummy)
GM.DamageTarget(20)
Eventually(function() return GetHealth(dummy) < GetMaxHealth(dummy) end, "a wounded dummy")
GM.Heal()
Eventually(function() return GetHealth(dummy) == GetMaxHealth(dummy) end, "a healed dummy")

local function ResetOwnCooldowns()
	TargetUnit("0x0")
	GM.ResetCooldowns()
	TargetUnit(dummy)
end

-- What the server says to a cast: "started", "ok" or "failed:<n>".
local function CastResult(spellId, target)
	Assert(CastSpell(spellId, target), "the client should send the cast of " .. spellId)
	Eventually(function() return LastCastResult() ~= "pending" end, "an answer to the cast of " .. spellId)
	return LastCastResult()
end

local function Channel(count)
	CastResult(FIRE_BARRAGE, dummy)
	Assert(WaitUntil(function() return ChannelStartCount(me) == count end, 5000, "a channel"),
		"Fire Barrage should be ready after the reset, got " .. LastCastResult())
	Eventually(function() return not IsChanneling(me) end, "the end of the channel")
end

-- The global cooldown refuses Fire Barrage, which has none of its own yet.
Assert(CastResult(FROST_ARMOR, me) == "ok", "Frost Armor should go off, got " .. LastCastResult())
Assert(CastResult(FIRE_BARRAGE, dummy) == FAILED_NOT_READY, "the global cooldown should refuse Fire Barrage, got " .. LastCastResult())
GM.ResetCooldowns()
Assert(CastResult(FIRE_BARRAGE, dummy) == FAILED_NOT_READY, "a reset of the target must not touch the own cooldowns, got " .. LastCastResult())
ResetOwnCooldowns()
local mana = GetPower(me)
Channel(1)
Eventually(function() return GetPower(me) < mana end, "spent mana")
Assert(IsSpellOnCooldown(FIRE_BARRAGE), "the client should know the cooldown")

TargetUnit("0x0")
GM.RestorePower()
Eventually(function() return GetPower(me) == GetMaxPower(me) end, "full mana")
TargetUnit(dummy)

Assert(CastResult(FIRE_BARRAGE, dummy) == FAILED_NOT_READY, "Fire Barrage should be on cooldown, got " .. LastCastResult())
ResetOwnCooldowns()
Eventually(function() return not IsSpellOnCooldown(FIRE_BARRAGE) end, "no cooldown in the client")
Channel(2)
TargetUnit("0x0")
GM.DestroyMonster(dummy)

-- ---------------------------------------------------------------------------------------------
-- Godmode: every object can be used, and the client learns that for those it knows already
-- ---------------------------------------------------------------------------------------------

local barrier = GM.CreateObject(BARRIER, 0)

-- The answer comes after everything sent before was handled, so what was refused stays refused.
local function CheckStillClosed(when)
	UseObject(barrier)
	GM.CheckLoS(barrier)
	Sleep(200)
	Assert(GetObjectState(barrier) == 0, "the barrier should stay closed " .. when)
end

Assert(GetObjectDynamicFlags(barrier) == 0, "nobody should be able to use the barrier")
CheckStillClosed("without godmode")
GM.Godmode(true)
Eventually(function() return GetObjectDynamicFlags(barrier) == INTERACTABLE_AND_DIRECT_USE end, "a usable barrier in godmode")
UseObject(barrier)
Eventually(function() return GetObjectState(barrier) == 1 end, "an open barrier")
UseObject(barrier)
Eventually(function() return GetObjectState(barrier) == 0 end, "a closed barrier")
GM.Worldport(0, homeX - 12, homeY, homeZ, 0)
CheckStillClosed("from 20 m away")
GM.Worldport(0, homeX + 8, homeY, homeZ, 0)
GM.Godmode(false)
Eventually(function() return GetObjectDynamicFlags(barrier) == 0 end, "an unusable barrier after godmode")
CheckStillClosed("after godmode")
GM.DestroyObject(barrier)

-- ---------------------------------------------------------------------------------------------
-- The realm: time of day and shutdown. Both outlive the scenario, so they are taken back whatever happens.
-- ---------------------------------------------------------------------------------------------

local function CheckTimeOfDay()
	-- The node stamps the time a moment after the change, so only the minute is exact.
	Assert(GM.SetTimeOfDay("03:00"):match("^03:00:0"), "it should be three o'clock")
	Assert(GM.SetTimeOfDay("22:15", 2):match("^22:15:0"), "it should be a quarter past ten")

	-- Back to the realm's clock, which is the one of this machine in UTC.
	local hours, minutes, seconds = GM.ResetTimeOfDay(1):match("^(%d%d):(%d%d):(%d%d)$")
	local drift = math.abs(hours * 3600 + minutes * 60 + seconds - os.time() % 86400)
	Assert(math.min(drift, 86400 - drift) <= 10, "the reset should bring the system time back, it is " .. drift .. " s off")
end

local function CheckShutdown()
	Assert(GM.ScheduleShutdown(1800) == 1800, "the realm should announce the shutdown")
	Assert(GM.ScheduleShutdown(900) == 900, "a new shutdown should replace the first one")
	Assert(GM.CancelShutdown(), "the realm should announce the cancellation")
end

local isTimeFine, timeError = pcall(CheckTimeOfDay)
if not isTimeFine then
	pcall(GM.ResetTimeOfDay)
	error(timeError, 0)
end
local isShutdownFine, shutdownError = pcall(CheckShutdown)
if not isShutdownFine then
	-- Times out if none is pending
	pcall(GM.CancelShutdown)
	error(shutdownError, 0)
end

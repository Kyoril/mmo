-- e2e-own-character: dly
-- e2e-timeout: 300
--
-- The first content to use the daily quest system. quest_reset.cpp has been in the tree for a
-- while with nothing flagged Daily to exercise it, so this covers the half that does not need a
-- clock: a daily can be taken and turned in, and once turned in it cannot be taken again in the
-- same day.
--
-- That second half is the one worth pinning. Daily (0x0040) and Repeatable (0x0200) both satisfy
-- IsRepeatableQuest, and a daily authored with the wrong bit would be immediately repeatable --
-- indistinguishable from working until someone farms it in a loop. Rolling the boundary itself
-- needs the server's clock and is not covered here.
--
-- The dailies open with quest 59, which in turn needs 123: the scenario does both first.

local THIN_THE_OSSUARY = 62      -- daily: slay 8 Gravewardens
local GRAVEWARDEN = 92
local REWARD = 1200

local REGISTERS_OF_THE_CHOIR = 123  -- read three registers in the abbey cloister
local SILENCE_THE_CANTOR = 59       -- slay Cantor Veyr
local VEYR = 88
local OPEN = 39
local REGISTERS = { { 48, 117.7, 29.6, 339.9 }, { 49, 120.7, 29.6, 350.1 }, { 50, 127.7, 29.6, 341.9 } }

GM.Godmode(true)
GM.LevelUp(9)
Assert(WaitUntil(function() return GetLevel(Me()) >= 10 end, 15000, "reaches the level cap"),
	"dailies are minlevel 10, so the character has to be capped first")

local function KillSpawned(entry, count)
	for i = 1, count do
		local g = GM.CreateMonster(entry)
		Assert(g ~= nil, "target " .. i .. " should spawn")
		TargetUnit(g)
		GM.KillTarget()
		Assert(WaitUntil(function() return not IsAlive(g) end, 15000, "target " .. i .. " dies"),
			"kill " .. i .. " should register")
		-- Map 0's instance is shared between scenarios; leaving corpses of a common entry behind
		-- makes later FindUnitByEntry calls ambiguous.
		GM.DestroyMonster(g)
	end
end

local function TurnIn(questId, copper)
	local before = GetMoney()
	GM.TurnInQuest(questId, 0)
	Assert(WaitUntil(function() return GetMoney() >= before + copper end, 15000, "quest " .. questId .. " pays out"),
		"quest " .. questId .. " should reward " .. copper .. " copper")
end

--- Kills the undead around the registers: Open cannot be cast in combat.
local function ClearField()
	local me = Me()
	for _, entry in ipairs({ 222, 223, 224 }) do
		for _ = 1, 8 do
			local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
			if not guid or GetDistance(me, guid) > 30 or not IsAlive(guid) then break end
			TargetUnit(guid)
			GM.KillTarget()
			WaitUntil(function() return not IsAlive(guid) end, 10000, "hostile dies")
			Sleep(300)
		end
	end
end

-- === Prerequisites: the registers and the Cantor ===
local home = { GetPosX(Me()), GetPosY(Me()), GetPosZ(Me()) }
GM.AcceptQuest(REGISTERS_OF_THE_CHOIR)
for _, r in ipairs(REGISTERS) do
	GM.Worldport(0, r[2] - 1.5, r[3] + 0.6, r[4], 0)
	Sleep(1200)
	ClearField()
	local register
	Assert(WaitUntil(function()
		register = FindNearestObjectByEntry(r[1], r[2], r[3], r[4])
		return register ~= nil
	end, 10000, "register in view"), "register " .. r[1] .. " should be there for a player on the quest")
	Assert(CastSpellOnObject(OPEN, register), "the Open cast should be accepted")
	Assert(WaitUntil(function() return LastCastResult() == "ok" end, 9000, "register read"),
		"register " .. r[1] .. " should be readable, cast " .. LastCastResult())
	Sleep(500)
end
TurnIn(REGISTERS_OF_THE_CHOIR, 210)
GM.Worldport(0, home[1], home[2], home[3], 0)
Sleep(1200)
GM.AcceptQuest(SILENCE_THE_CANTOR)
KillSpawned(VEYR, 1)
TurnIn(SILENCE_THE_CANTOR, 3000)
GM.ClearInventory()

-- === First run of the day: it should behave like any other quest ===
GM.AcceptQuest(THIN_THE_OSSUARY)
KillSpawned(GRAVEWARDEN, 8)

local before = GetMoney()
GM.TurnInQuest(THIN_THE_OSSUARY, 0)
Assert(WaitUntil(function() return GetMoney() >= before + REWARD end, 15000, "daily pays out"),
	"the daily should reward " .. REWARD .. " copper on its first completion")
Log("Daily 62 accepted and turned in")

-- === Second run the same day: it must not be available again ===
local afterFirst = GetMoney()
GM.AcceptQuest(THIN_THE_OSSUARY)
KillSpawned(GRAVEWARDEN, 8)
GM.TurnInQuest(THIN_THE_OSSUARY, 0)

-- Give the server the same amount of time the successful turn-in needed, so this is a real
-- opportunity to pay out rather than a race the assertion happens to win.
Sleep(5000)
Assert(GetMoney() < afterFirst + REWARD,
	"a daily already completed today must not pay out a second time (money went from "
		.. afterFirst .. " to " .. GetMoney() .. ")")
Log("Daily 62 correctly refused a second completion in the same day")

GM.Godmode(false)
Assert(not IsDisconnected(), "world server should still be alive")

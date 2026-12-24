-- e2e-timeout: 420
-- e2e-own-character: kgr
--
-- The marauder quests of the Kingsroad Waypost (135-138), the carpenter's quest (139) and the
-- optional glider quests on the Gale Eyrie (140, 141). See docs/kingsroad.md.
--
--   * Clues at the wagon and ash billets: chests that hold a quest item.
--   * Signal lanterns: object-use credit on quest objects.
--   * The tally book: quest loot of a named enemy on the lookout of the tower.
--   * The beacon on the platform: credit, then the rest of the gang comes up the hill.
--   * Storm feathers: quest objects with loot.
--   * Murrow is not in the world by herself; summoned here, she kills count for the quest.

local me = Me()
local MARAUDER, VETCH, MURROW = 66, 229, 232
local TALLY_BOOK, FEATHER, GLIDER = 349, 350, 357
local CLUE_ITEMS, ASH_BILLET = { [60] = 358, [61] = 359, [62] = 360 }, 361
local OPEN = 39

local VANE = { -206.5, 4.1, 458.2 }
local WILMOT = { -36.5, 1.4, 556.5 }
local ISBEL = { 38.6, 65.6, 690.2 }
local CLUES = { [60] = { -140.2, 1.9, 468.4 }, [61] = { -131.4, 2.7, 475.6 }, [62] = { -135.2, 3.1, 476.0 } }
local SIGNALS = { [63] = { -270.7, 3.1, 465.2 }, [64] = { -293.6, -2.0, 377.2 }, [65] = { -337.6, 0.6, 399.3 } }
local PLATFORM = { -283.0, 9.8, 403.0 }
local BEACON = { -280.9, 9.7, 401.3 }
local TRUNKS = { { -48.75, 0.3, 440.1 }, { 19.1, 3.3, 457.4 }, { -46.0, 1.3, 601.25 } }
local FEATHERS = { { 22.0, 53.3, 644.0 }, { 48.0, 63.3, 660.0 }, { 14.0, 62.2, 690.0 }, { 26.0, 66.4, 730.0 }, { 34.0, 68.0, 770.0 } }

local function Port(p, dx, dz)
	GM.Worldport(0, p[1] + (dx or 0), p[2] + 0.4, p[3] + (dz or 0), 0)
	Sleep(1200)
end

local function Find(finder, entry, p, what)
	local guid
	Assert(WaitUntil(function()
		guid = finder(entry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what), what .. " should be there")
	return guid
end

local function Kill(guid)
	TargetUnit(guid)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(guid) end, 10000, "target dies"), "the target should die")
end

local function KillAround(entries, range)
	for _, entry in ipairs(entries) do
		for _ = 1, 12 do
			local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
			if not guid or GetDistance(me, guid) > range then break end
			Kill(guid)
			Sleep(150)
		end
	end
end

local function Use(entry, p, what)
	Port(p, 1.3, 0)
	KillAround({ MARAUDER, 44, 48, 49, 67, 231 }, 40)
	local guid = Find(FindNearestObjectByEntry, entry, p, what)
	-- what was left behind at the last place keeps the character in combat until it gives up
	for _ = 1, 12 do
		CastSpellOnObject(OPEN, guid)
		local done = WaitUntil(function()
			local result = LastCastResult()
			return result == "ok" or string.sub(result, 1, 6) == "failed"
		end, 9000, what .. " used")
		if done and LastCastResult() == "ok" then return guid end
		Log(what .. ": " .. tostring(LastCastResult()))
		KillAround({ MARAUDER, 44, 48, 49, 67, 231 }, 40)
		Sleep(2000)
	end
	Fail(what .. " should be usable")
end

local function Take(itemId, count, what)
	Sleep(700)
	for slot = 0, 5 do TakeLootItem(slot) end
	Assert(WaitUntil(function() return GetItemCount(itemId) >= count end, 6000, what), what .. " should be lootable")
end

local function Collect(entry, p, itemId, count, what)
	local chest = Use(entry, p, what)
	Take(itemId, count, what)
	ReleaseLoot(chest)
end

local function Accept(questId, entry, p)
	Port(p, 1.5, 1.0)
	AcceptQuestFrom(Find(FindNearestUnitByEntry, entry, p, "giver of " .. questId), questId)
	Sleep(600)
end

local function TurnIn(questId, entry, p, choice)
	Port(p, 1.5, 1.0)
	-- at the level cap a quest pays money only
	local xp, level, money = GetXp(), GetLevel(me), GetMoney()
	TurnInQuestAt(Find(FindNearestUnitByEntry, entry, p, "ender of " .. questId), questId, choice or 0)
	Assert(WaitUntil(function() return GetXp() ~= xp or GetLevel(me) ~= level or GetMoney() ~= money end, 10000, "reward"),
		"quest " .. questId .. " should be complete and pay its reward")
	Log("quest " .. questId .. " rewarded")
end

GM.LevelUp(7 - GetLevel(me))
GM.Godmode(true)
Sleep(500)

Accept(135, 62, VANE)
for entry, p in pairs(CLUES) do Collect(entry, p, CLUE_ITEMS[entry], 1, "clue " .. entry) end
TurnIn(135, 62, VANE)

Accept(136, 62, VANE)
for entry, p in pairs(SIGNALS) do Use(entry, p, "signal lantern " .. entry) end
Port(PLATFORM, -1, 11)
KillAround({ MARAUDER }, 60)
TurnIn(136, 62, VANE)

Accept(137, 62, VANE)
Port(PLATFORM)
local vetch = Find(FindNearestUnitByEntry, VETCH, PLATFORM, "Lorcan Vetch")
Assert(GetPosY(vetch) > 9.0, "Vetch stands on the lookout, not below it: " .. GetPosY(vetch))
Kill(vetch)
Sleep(500)
GM.Worldport(0, GetPosX(vetch) + 0.8, GetPosY(vetch) + 0.3, GetPosZ(vetch), 0)
Sleep(1200)
LootUnit(vetch)
Take(TALLY_BOOK, 1, "the tally book")
ReleaseLoot(vetch)
TurnIn(137, 62, VANE)

Accept(138, 62, VANE)
KillAround({ MARAUDER, 48, 49 }, 120)
Port(BEACON, -1.2, 0.8)
KillAround({ VETCH, MARAUDER, 48, 49 }, 45)
Use(66, BEACON, "the beacon")
Assert(WaitUntil(function()
	local raider = FindNearestUnitByEntry(MARAUDER, PLATFORM[1], PLATFORM[2], PLATFORM[3])
	return raider ~= nil and IsAlive(raider) and GetDistance(me, raider) < 6.0
end, 45000, "a raider reaches the platform"), "the gang should come up the stairs to whoever lit the beacon")
KillAround({ MARAUDER, 48, 49 }, 45)
TurnIn(138, 62, VANE, 1)

Accept(139, 227, WILMOT)
for n, p in ipairs(TRUNKS) do Collect(67, p, ASH_BILLET, n, "billet " .. n) end
TurnIn(139, 227, WILMOT)

GM.LevelUp(10 - GetLevel(me))
Sleep(500)
Accept(140, 230, ISBEL)
for n, p in ipairs(FEATHERS) do Collect(68, p, FEATHER, n, "storm feather " .. n) end
TurnIn(140, 230, ISBEL)

Accept(141, 230, ISBEL)
Port({ 50.0, 68.1, 776.0 })
Assert(FindNearestUnitByEntry(MURROW, 50.0, 68.1, 776.0) == nil, "Murrow is not in the world by herself")
GM.CreateMonster(MURROW)
local murrow = Find(FindNearestUnitByEntry, MURROW, { 50.0, 68.1, 776.0 }, "Murrow")
Log("Murrow: level " .. GetLevel(murrow) .. ", health " .. GetMaxHealth(murrow))
Kill(murrow)
TurnIn(141, 230, ISBEL)
Assert(GetItemCount(GLIDER) == 1, "Isbel hands over her glider")

-- e2e-timeout: 1200
-- e2e-own-character: vsp
--
-- The valley's south way (quests 110-121, docs/valley-south-path.md): a level 5 character walks
-- from Briarwatch through the woods, crosses at Old Tam's ferry and is sent on to the Wainbrooks.
-- Every quest is taken from its giver and handed in at its ender as a player does it, and xp is
-- earned, not granted, so the end checks that the way carries a character to level 7.
--
--   * 110 handoff, 111 drop + object use, 112 escort with an ambush (OnQuestAccept follow,
--     QuestStatus-gated area trigger, arrival credit, reward triggers),
--   * 113/115/118 object use, 114 kills, 116 lantern -> waves -> named leader,
--   * 117 gathering from world objects, 119 a herd led home with a quest item,
--   * 120 a delivery across the river with the ferry, 121 the west bank entry.

local me = Me()

-- units
local THALRIC, HOBB, ALDO, BERRIN, GARTH, DUNSTAN, ELSPETH, LARK = 36, 201, 202, 203, 204, 205, 206, 207
local TAM, JORY, HESPER = 139, 200, 133
local BOAR, WOLF, POACHER, THIEF, SOW, WAYLAYER, CRAKE = 208, 209, 210, 211, 213, 214, 215
-- objects
local TIMBER, VENT, SNARE, LANTERN, MALLOW, FEVERFEW, HEARTH = 40, 41, 42, 43, 44, 45, 46
-- items
local ARMBAND, MALLOW_ROOT, FEVERFEW_BUNCH, TURNIP_SACK, EEL = 250, 251, 252, 253, 254
-- area triggers
local AT_AMBUSH, AT_CART, AT_PASTURE = 60, 61, 62
-- the ferry's gossip at the east landing
local MENU_EAST, OPTION_CROSS = 50, 1

local POS = {
	thalric = { -60.0, 0.9, 551.0 },
	aldo = { -217.0, 18.5, 748.0 },
	berrin = { -226.0, 19.4, 757.0 },
	camp = { -270.0, 16.7, 810.0 },
	timber = { -268.0, 16.52, 815.0 },
	ambush = { -190.75, 16.87, 728.0 },
	cart = { -152.0, 13.88, 700.0 },
	lark = { -190.0, 22.5, 647.0 },
	pasture = { -188.0, 22.65, 652.0 },
	sows = { { -140.0, 16.72, 680.0 }, { -125.0, 11.18, 700.0 }, { -150.0, 12.1, 722.0 }, { -164.25, 15.41, 735.0 } },
	hobb = { -191.0, 22.6, 818.0 },
	vents = { { -205.0, 22.46, 832.0 }, { -208.0, 23.24, 803.0 }, { -176.0, 21.85, 806.0 }, { -178.0, 22.07, 830.0 } },
	garth = { -163.0, 16.9, 900.0 },
	boars = { { -150.9, 11.9, 720.2 }, { -140.3, 13.3, 743.0 }, { -163.3, 22.5, 771.3 }, { -120.3, 10.9, 700.0 },
		{ -144.4, 15.8, 687.7 }, { -142.0, 16.9, 848.6 }, { -130.2, 13.6, 879.9 }, { -118.4, 13.4, 913.7 } },
	snares = { { -190.0, 19.3, 880.0 }, { -158.0, 18.04, 868.0 }, { -178.94, 13.08, 924.37 }, { -187.79, 12.5, 931.1 },
		{ -145.0, 12.49, 925.0 }, { -158.88, 2.18, 941.95 } },
	dunstan = { -190.0, -0.3, 965.0 },
	lantern = { -186.0, 0.13, 960.0 },
	elspeth = { -115.0, 0.5, 1019.0 },
	mallow = { { -104.35, 3.69, 1003.87 }, { -125.0, -0.22, 1000.0 }, { -127.5, -0.35, 1017.0 }, { -130.0, -0.5, 1030.0 },
		{ -118.0, 1.37, 1040.0 }, { -91.25, 10.8, 1028.0 } },
	feverfew = { { -91.3, 11.66, 1047.2 }, { -88.4, 12.29, 1044.6 }, { -79.0, 13.9, 1040.0 }, { -70.8, 13.83, 1055.3 },
		{ -101.7, 10.91, 1060.4 }, { -97.35, 11.64, 1063.3 } },
	hearth = { -82.0, 13.89, 1076.0 },
	jory = { -277.5, 0.85, 699.0 },
	tam = { -347.1, 0.53, 687.1 },
	westArrival = { -343.0, 1.0, 690.0 },
	hesper = { -712.0, 26.71, 562.0 },
}

local function Port(p, dx, dz)
	GM.Worldport(0, p[1] + (dx or 0), p[2] + 0.6, p[3] + (dz or 0), 0)
	Sleep(1200)
end

local function Unit(entry, p, what)
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestUnitByEntry(entry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should stand at their place")
	return guid
end

local function Object(entry, p, what)
	local guid
	Assert(WaitUntil(function()
		guid = FindNearestObjectByEntry(entry, p[1], p[2], p[3])
		return guid ~= nil
	end, 10000, what .. " in view"), what .. " should be there for a player on the quest")
	return guid
end

local function Snapshot()
	return { xp = GetXp(), money = GetMoney(), level = GetLevel(me) }
end

local function Changed(s)
	return GetXp() ~= s.xp or GetMoney() ~= s.money or GetLevel(me) ~= s.level
end

local rewarded = 0

-- Takes a quest at its giver, as a player does.
local function Take(entry, p, questId, what)
	Port(p, 2, 0)
	AcceptQuestFrom(Unit(entry, p, what), questId)
	Sleep(1000)
end

-- Hands a quest in at its ender; the reward is the proof that every credit arrived.
local function HandIn(entry, p, questId, what, noPort)
	if not noPort then
		Port(p, 2, 0)
	end
	local s = Snapshot()
	local done = false
	-- right after a teleport the ender may not be known to the server's view of us yet: retry
	for attempt = 1, 4 do
		TurnInQuestAt(Unit(entry, p, what), questId)
		if WaitUntil(function() return Changed(s) end, 5000, "quest " .. questId .. " rewarded") then
			done = true
			break
		end
		Log("quest " .. questId .. ": no reward yet from " .. what .. ", attempt " .. attempt)
		Sleep(1500)
	end
	Assert(done, "quest " .. questId .. " should be complete and paid out by " .. what)
	rewarded = rewarded + 1
	Log("Quest " .. questId .. " rewarded (level " .. GetLevel(me) .. ", xp " .. GetXp() .. ")")
end

local function Kill(guid)
	TargetUnit(guid)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(guid) end, 10000, "target dies"), "GM.KillTarget should kill the target")
end

local function KillAll(entry, range)
	for _ = 1, 12 do
		local guid = FindNearestUnitByEntry(entry, GetPosX(me), GetPosY(me), GetPosZ(me))
		if not guid or (range and GetDistance(me, guid) > range) then return end
		Kill(guid)
		Sleep(300)
	end
end

local HOSTILES = { BOAR, WOLF, POACHER, THIEF, WAYLAYER, CRAKE }

local function ClearField()
	for _, entry in ipairs(HOSTILES) do
		KillAll(entry, 40)
	end
end

-- World objects are used through the generic Open spell (a 5 s cast), as the game client does it.
local OPEN = 39

local function UseObject(guid, what)
	for attempt = 1, 5 do
		Assert(CastSpellOnObject(OPEN, guid), "the Open cast on " .. what .. " should be accepted")
		local done = WaitUntil(function()
			local result = LastCastResult()
			return result == "ok" or string.sub(result, 1, 6) == "failed"
		end, 9000, what .. " used")
		if done and LastCastResult() == "ok" then
			return
		end
		Log(what .. ": cast " .. tostring(LastCastResult()) .. ", clearing the field (attempt " .. attempt .. ")")
		ClearField()
		Sleep(2500)
	end
	Fail(what .. " should be usable (cast result " .. tostring(LastCastResult()) .. ")")
end

local function UseAt(entry, p, what)
	Port(p, 1.5, 0)
	ClearField()
	UseObject(Object(entry, p, what), what)
	Sleep(400)
end

local function GatherAt(entry, p, itemId, what)
	Port(p, 1.2, 0)
	ClearField()
	local before = GetItemCount(itemId)
	local guid = Object(entry, p, what)
	UseObject(guid, what)
	-- the loot window opens a moment after the cast: keep taking until the item arrives
	Assert(WaitUntil(function()
		for slot = 0, 3 do
			TakeLootItem(slot)
		end
		return GetItemCount(itemId) > before
	end, 8000, what), what .. " should give its item")
	ReleaseLoot(guid)
	Sleep(300)
end

-- ------------------------------------------------------------------------------------------------
-- Setup: a level 5 character, unkillable, at noon.
-- ------------------------------------------------------------------------------------------------
if GetLevel(me) < 5 then
	GM.LevelUp(5 - GetLevel(me))
end
Assert(WaitUntil(function() return GetLevel(me) == 5 end, 10000, "level 5"), "the scenario starts at level 5, got " .. GetLevel(me))
GM.Godmode(true)
GM.SetTimeOfDay("12:00", 1)
-- A fresh character just saw its intro, and a finished cutscene blocks the next for 30 s; the
-- ferry's camera flight comes much later, so nothing waits here.

-- 110 Timber for the Builders: Briarwatch sends the player into the woods.
Take(THALRIC, POS.thalric, 110, "Thalric Stonehammer")
HandIn(ALDO, POS.aldo, 110, "Aldo Fennick")

-- 111 Counted Logs: an armband from the thieves, the Fennick mark on the stolen pile.
Take(ALDO, POS.aldo, 111, "Aldo Fennick")
Port(POS.camp, 0, 0)
for _ = 1, 20 do
	if GetItemCount(ARMBAND) >= 1 then break end
	local thief = FindNearestUnitByEntry(THIEF, POS.camp[1], POS.camp[2], POS.camp[3])
	if thief then
		GM.Worldport(0, GetPosX(thief) + 1.5, GetPosY(thief) + 0.6, GetPosZ(thief), 0)
		Sleep(800)
		Kill(thief)
		Sleep(500)
		LootUnit(thief)
		Sleep(800)
		for slot = 0, 3 do
			TakeLootItem(slot)
		end
		Sleep(400)
		ReleaseLoot(thief)
	else
		Sleep(5000)     -- the camp respawns
	end
end
Assert(GetItemCount(ARMBAND) >= 1, "a Red-Band Timber Thief should drop the Thorn-Marked Armband")
UseAt(TIMBER, POS.timber, "the stolen timber pile")
HandIn(ALDO, POS.aldo, 111, "Aldo Fennick")

-- 112 The Cart Must Roll: Berrin follows, the ambush springs, the cart is reached.
Port(POS.berrin, 2, 0)
local berrin = Unit(BERRIN, POS.berrin, "Berrin Fennick")

-- An escort that ends early sends Berrin home, so the next player finds him at his place: once
-- abandoned on the trail, once with the escorting player gone from the world.
local function NearHome(guid)
	local dx, dz = GetPosX(guid) - POS.berrin[1], GetPosZ(guid) - POS.berrin[3]
	return dx * dx + dz * dz < 16
end
local function DragBerrin()
	AcceptQuestFrom(berrin, 112)
	Sleep(1000)
	-- along the cart road, short of the ambush and away from the thieves' camp he would fight
	MoveTo(-206.0, 18.5, 742.0, 20000)
	Assert(WaitUntil(function() return not NearHome(berrin) end, 20000, "Berrin sets out"), "Berrin should follow on accept")
	Sleep(2000)
end
DragBerrin()
AbandonQuest(112)
Assert(WaitUntil(function() return NearHome(berrin) end, 40000, "Berrin home after abandon"),
	"Berrin should walk home when the escort is abandoned")
Port(POS.berrin, 2, 0)
berrin = Unit(BERRIN, POS.berrin, "Berrin Fennick")
DragBerrin()
ExpectDisconnect()
Assert(LoginElsewhere(15000), "second login should be accepted")
Assert(WaitUntil(function() return IsDisconnected() end, 15000, "session displaced"), "first session should be kicked")
Assert(Reconnect(30000), "reconnect")
me = Me()
AbandonQuest(112)
Port(POS.berrin, 2, 0)
berrin = Unit(BERRIN, POS.berrin, "Berrin Fennick")
Assert(WaitUntil(function() return NearHome(berrin) end, 40000, "Berrin home after the escort left"),
	"Berrin should walk home when the escorting player leaves the world")
AcceptQuestFrom(berrin, 112)
Assert(MoveTo(POS.ambush[1], POS.ambush[2], POS.ambush[3], 60000), "the trail to the ambush spot should be walkable")
Assert(WaitUntil(function() return GetDistance(me, berrin) < 9 end, 30000, "Berrin follows"),
	"Berrin should follow the player along the trail")
SendAreaTrigger(AT_AMBUSH)
Assert(WaitUntil(function() return CountUnitsByEntry(WAYLAYER) >= 2 end, 10000, "ambush springs"),
	"two Red-Band Waylayers should jump the escort")
KillAll(WAYLAYER, 60)
Assert(IsAlive(berrin), "Berrin should live through the ambush")
Assert(MoveTo(POS.cart[1], POS.cart[2], POS.cart[3], 60000), "the way to the wood cart should be walkable")
Assert(WaitUntil(function() return GetDistance(me, berrin) < 9 end, 30000, "Berrin at the cart"),
	"Berrin should reach the wood cart with the player")
SendAreaTrigger(AT_CART)
Sleep(1500)
-- Berrin trails a few steps behind and keeps walking after the player stops; what the client
-- shows runs ahead of the server, so step up to him and hand in until he takes it
do
	local s = Snapshot()
	local done = false
	for attempt = 1, 6 do
		MoveTo(GetPosX(berrin), GetPosY(berrin), GetPosZ(berrin), 10000)
		Sleep(1500)
		TurnInQuestAt(berrin, 112)
		if WaitUntil(function() return Changed(s) end, 4000, "quest 112 rewarded") then
			done = true
			break
		end
		Log("Berrin out of reach, attempt " .. attempt)
	end
	Assert(done, "quest 112 should be complete and paid out by Berrin Fennick")
	rewarded = rewarded + 1
	Log("Quest 112 rewarded (level " .. GetLevel(me) .. ", xp " .. GetXp() .. ")")
end

-- 119 Sweethearts in the Wood: turnips, three sows, the pasture.
Take(LARK, POS.lark, 119, "Lark Dunmore")
Assert(WaitUntil(function() return GetItemCount(TURNIP_SACK) >= 1 end, 8000, "sack handed over"),
	"accepting the quest should hand over Lark's Turnip Sack")
local lured, luredCount = {}, 0
Port(POS.sows[1], 4, 0)
for _, spot in ipairs(POS.sows) do
	if luredCount >= 3 then break end
	Assert(MoveTo(spot[1] + 4, spot[2], spot[3], 60000), "the woods east of the pasture should be walkable")
	local sow = FindNearestUnitByEntry(SOW, spot[1], spot[2], spot[3])
	if sow and not lured[sow] and GetDistance(me, sow) < 22 then
		TargetUnit(sow)
		Assert(UseItem(TURNIP_SACK, sow), "the turnip sack should be in the backpack")
		if WaitUntil(function() return GetDistance(me, sow) < 6 end, 15000, "sow follows") then
			lured[sow] = true
			luredCount = luredCount + 1
			Log("Sow " .. luredCount .. " follows")
		end
		Sleep(1700)
	end
end
Assert(luredCount >= 3, "three Wandering Sows should follow the turnips (got " .. luredCount .. ")")
Assert(MoveTo(POS.pasture[1], POS.pasture[2], POS.pasture[3], 120000), "the way back to the pasture should be walkable")
Assert(WaitUntil(function()
	for sow in pairs(lured) do
		if GetDistance(me, sow) > 9 then return false end
	end
	return true
end, 45000, "the herd arrives"), "the sows should follow the player to the pasture")
Sleep(4000)
SendAreaTrigger(AT_PASTURE)
Sleep(2500)
HandIn(LARK, POS.lark, 119, "Lark Dunmore")

-- 113 Before the Wind Turns: three vents.
Take(HOBB, POS.hobb, 113, "Hobb Sootwell")
for index = 1, 3 do
	UseAt(VENT, POS.vents[index], "heap vent " .. index)
end
HandIn(HOBB, POS.hobb, 113, "Hobb Sootwell")

-- 114 Too Many Tusks, 115 Snares in the Thicket.
Take(GARTH, POS.garth, 114, "Garth Holloway")
-- the boars roam the trail from the pasture to the lodge: walk their grounds until six are down
local killed = 0
for round = 1, 3 do
	for _, spot in ipairs(POS.boars) do
		if killed >= 6 then break end
		Port(spot, 2, 0)
		local boar = FindNearestUnitByEntry(BOAR, spot[1], spot[2], spot[3])
		if boar and GetDistance(me, boar) < 40 then
			GM.Worldport(0, GetPosX(boar) + 1.5, GetPosY(boar) + 0.6, GetPosZ(boar), 0)
			Sleep(800)
			Kill(boar)
			killed = killed + 1
		end
	end
	if killed >= 6 then break end
	Sleep(30000)     -- wait for respawns
end
Assert(killed >= 6, "six Thicket Boars should be found along the trail, killed " .. killed)
HandIn(GARTH, POS.garth, 114, "Garth Holloway")
Take(GARTH, POS.garth, 115, "Garth Holloway")
for index = 1, 5 do
	UseAt(SNARE, POS.snares[index], "poacher's snare " .. index)
end
HandIn(GARTH, POS.garth, 115, "Garth Holloway")

-- 116 A Light on the Water: the lantern calls two waves of poachers and then Wenlow Crake.
Take(DUNSTAN, POS.dunstan, 116, "Dunstan Rowe")
Assert(FindUnitByEntry(CRAKE) == nil, "Wenlow Crake must not be about before the lantern is lit")
UseAt(LANTERN, POS.lantern, "Dunstan's lantern")
Assert(WaitUntil(function() return CountUnitsByEntry(POACHER) >= 2 end, 15000, "first wave"),
	"lighting the lantern should bring the first poachers across")
local crake
Assert(WaitUntil(function()
	KillAll(POACHER, 45)
	crake = FindUnitByEntry(CRAKE)
	return crake ~= nil
end, 90000, "Crake comes"), "Wenlow Crake should come after the waves")
Kill(crake)
KillAll(POACHER, 45)
HandIn(DUNSTAN, POS.dunstan, 116, "Dunstan Rowe")

-- 117 Mallow and Feverfew, 118 The Stones Remember.
Take(ELSPETH, POS.elspeth, 117, "Elspeth Mallow")
for index = 1, 5 do
	GatherAt(MALLOW, POS.mallow[index], MALLOW_ROOT, "mallow " .. index)
end
for index = 1, 4 do
	GatherAt(FEVERFEW, POS.feverfew[index], FEVERFEW_BUNCH, "feverfew " .. index)
end
HandIn(ELSPETH, POS.elspeth, 117, "Elspeth Mallow")
Take(ELSPETH, POS.elspeth, 118, "Elspeth Mallow")
UseAt(HEARTH, POS.hearth, "the moss-grown hearthstone")
HandIn(ELSPETH, POS.elspeth, 118, "Elspeth Mallow")

-- 120 Eel for the Ferryman: Jory rows the player across, Old Tam takes the eel.
Take(DUNSTAN, POS.dunstan, 120, "Dunstan Rowe")
Assert(WaitUntil(function() return GetItemCount(EEL) == 1 end, 8000, "eel handed over"),
	"accepting the quest should hand over the Smoked Backwater Eel")
Port(POS.jory, -2, -2)
SelectGossipOption(Unit(JORY, POS.jory, "Jory Carrow"), MENU_EAST, OPTION_CROSS)
Assert(WaitUntil(function()
	local dx, dz = GetPosX(me) - POS.westArrival[1], GetPosZ(me) - POS.westArrival[3]
	return dx * dx + dz * dz <= 100
end, 10000, "carried across"), "Jory should carry the player to the west landing")
Sleep(1500)
HandIn(TAM, POS.tam, 120, "Old Tam Carrow", true)
Assert(WaitUntil(function() return GetItemCount(EEL) == 0 end, 5000, "eel taken"), "Old Tam should take the eel")

-- 121 Across the River: on to the Wainbrooks.
AcceptQuestFrom(Unit(TAM, POS.tam, "Old Tam Carrow"), 121)
Sleep(1000)
HandIn(HESPER, POS.hesper, 121, "Goodwife Hesper Wainbrook")

Assert(rewarded == 12, "all twelve quests should be handed in, got " .. rewarded)
Assert(GetLevel(me) >= 7, "the south way should carry a character from level 5 to 7, ended at level " .. GetLevel(me))
Log("south way ok: level " .. GetLevel(me) .. ", xp " .. GetXp())

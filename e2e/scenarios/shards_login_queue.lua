-- e2e-stack: shards
-- e2e-companions: 6 shards_queue
-- e2e-companions-gm: 0
-- e2e-own-character: slq
-- e2e-timeout: 300
--
-- The world has four places on map 0. Of six ordinary players two wait in the login queue; this
-- character gets in as a game master. Whoever is in the game already keeps the right to a place, so a
-- player comes back from a dungeon although others wait. A place that gets free goes to the first
-- in the queue.

local COMPANIONS = { "Crowdslqa", "Crowdslqb", "Crowdslqc", "Crowdslqd", "Crowdslqe", "Crowdslqf" }

local me = Me()
local homeX, homeY, homeZ = GetPosX(me), GetPosY(me), GetPosZ(me)
local myName = ""

local function QueueLength()
	return GM.GetShards().queues[0] or 0
end

local function PlayersOnMap0()
	local players = 0
	for _, shard in ipairs(GM.GetShards().shards) do
		if shard.map == 0 then
			players = players + shard.players
		end
	end
	return players
end

-- Asks every companion for a sign of life. Those in the queue do not get the question.
local function CountInWorld()
	local before = GetWhisperCount()
	for _, name in ipairs(COMPANIONS) do
		SendChat(myName, "whisper", name)
	end
	Sleep(3000)
	return GetWhisperCount() - before
end

local function VisibleCompanion()
	for _, name in ipairs(COMPANIONS) do
		if FindUnitByName(name) ~= nil then
			return name
		end
	end
	return nil
end

GM.Godmode(true)

-- Asks the realm for the own name, which comes with no spawn packet.
Assert(WaitUntil(function()
	FindUnitByName("")
	return GetName(Me()) ~= ""
end, 10000, "own name"), "the character should learn its own name")
myName = GetName(Me())

Assert(WaitUntil(function() return QueueLength() == 2 and PlayersOnMap0() == 5 end, 60000, "the world is full"),
	"four companions and the game master should be in the world and two should wait, got " ..
	PlayersOnMap0() .. " and " .. QueueLength())
-- A companion has its place a moment before its script listens to whispers.
Assert(WaitUntil(function() return CountInWorld() == 4 end, 15000, "four answers"), "four companions should be in the world")

-- One of them goes to the dungeon and makes room for the first in the queue.
local traveller = nil
Assert(WaitUntil(function()
	traveller = VisibleCompanion()
	return traveller ~= nil
end, 20000, "a companion in this shard"), "a companion should be in the shard of the game master")

GM.Worldport(1, -17.0, 1.3, -32.0, 0)
GM.Godmode(true)
Sleep(1000)
Assert(QueueLength() == 2, "the game master took no place from the queue, so it should still have two, got " .. QueueLength())
GM.Summon(traveller)
Assert(WaitUntil(function() return FindUnitByName(traveller) ~= nil end, 30000, "companion in the dungeon"),
	traveller .. " should arrive in the dungeon")
Assert(WaitUntil(function() return QueueLength() == 1 and PlayersOnMap0() == 4 end, 30000, "the first in the queue gets in"),
	"the place on map 0 should go to the first in the queue")
Assert(WaitUntil(function() return CountInWorld() == 5 end, 20000, "five in the world"), "five companions should be in the world")

-- The way back is open although the world is full and somebody waits.
GM.Worldport(0, homeX, homeY, homeZ, 0)
GM.Summon(traveller)
Assert(WaitUntil(function() return PlayersOnMap0() == 6 end, 30000, "the companion is back on map 0"),
	"who is in the game already should get a place on map 0, players: " .. PlayersOnMap0())
Assert(QueueLength() == 1, "nobody else should have got in, waiting: " .. QueueLength())

-- Places get free, and the last one gets in.
local left = 0
for _, name in ipairs(COMPANIONS) do
	if QueueLength() == 0 then
		break
	end
	local players = PlayersOnMap0()
	SendChat("leave", "whisper", name)
	if WaitUntil(function() return PlayersOnMap0() < players or QueueLength() == 0 end, 8000, name .. " leaves") then
		left = left + 1
	end
end
Assert(QueueLength() == 0, "nobody should wait any more")
Assert(WaitUntil(function() return CountInWorld() == 6 - left end, 20000, "the last one is in the world"),
	"all companions that did not leave should be in the world")
Log(left .. " companions left before the last one got in")
GM.Godmode(false)

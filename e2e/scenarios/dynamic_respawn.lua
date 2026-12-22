-- e2e-timeout: 240
-- e2e-own-character: dr
-- e2e-companions: 5 bandit_camp_crowd
-- Regression: creatures respawn faster while many players are around, and before the corpse is gone.
--
-- Six players stand in the Forest Bandit camp at (-101, 137). Its spawn points have a respawn delay of
-- 27-36 s. Alone, a killed bandit is back after 57 s at the earliest (30 s corpse + 27 s), with loot on it
-- after more than 3 minutes. Six players halve the delay and start it at the death: 18 s at most, plus
-- up to 3 s until the spawn point looks at the players again.

local FOREST_BANDIT = 37
local BANDIT_MAGE = 39
local CAMP = { x = -101.0, y = 5.5, z = 137.0, points = 19 }
local COMPANIONS = { "Crowddra", "Crowddrb", "Crowddrc", "Crowddrd", "Crowddre" }
local KILLS = 3

local function aliveBandits()
	return CountUnitsByEntry(FOREST_BANDIT) + CountUnitsByEntry(BANDIT_MAGE)
end

local function allBandits()
	return CountUnitsByEntry(FOREST_BANDIT, true) + CountUnitsByEntry(BANDIT_MAGE, true)
end

local function crowdIsHere()
	for _, name in ipairs(COMPANIONS) do
		local companion = FindUnitByName(name)
		if companion == nil or GetDistance(Me(), companion) > 40 then
			return false
		end
	end
	return true
end

GM.Godmode(true)
GM.Worldport(0, CAMP.x, CAMP.y, CAMP.z, 0)
Assert(WaitUntil(crowdIsHere, 60000, "companions arrive"), "all five companions should stand in the camp")
Assert(WaitUntil(function() return aliveBandits() == CAMP.points end, 15000, "camp is up"),
	"expected " .. CAMP.points .. " living bandits, saw " .. aliveBandits())

-- The server counts players from a snapshot that is at most 2 s old
Sleep(2500)

for _ = 1, KILLS do
	local bandit = FindNearestUnitByEntry(FOREST_BANDIT, CAMP.x, CAMP.y, CAMP.z)
	Assert(bandit ~= nil, "a living Forest Bandit should be in the camp")
	TargetUnit(bandit)
	GM.KillTarget()
	Assert(WaitUntil(function() return not IsAlive(bandit) end, 5000, "bandit dies"), "the bandit should die")
end
TargetUnit("0x0")
Assert(aliveBandits() == CAMP.points - KILLS, "three bandits should be missing")

local killedAt = os.time()
Assert(WaitUntil(function() return aliveBandits() == CAMP.points end, 24000, "bandits are replaced"),
	"six players should get the bandits back within 24 s, alive: " .. aliveBandits())
Log("replaced after " .. (os.time() - killedAt) .. " s, bodies and bandits: " .. allBandits())
Assert(allBandits() > CAMP.points, "the bandits should be back while corpses are still around")

-- Never more than the spawn points allow, also once the corpses go
local deadline = os.time() + 45
while os.time() < deadline do
	Assert(aliveBandits() <= CAMP.points, "too many bandits: " .. aliveBandits())
	Sleep(1000)
end

GM.Godmode(false)

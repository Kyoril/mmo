-- e2e-own-character: hct
-- e2e-timeout: 180
--
-- Hollow Choir treasure chests. Every new instance rolls 20 % for each of three chest spawners
-- (triggers 219-221 on OnInstanceCreated), so this scenario cannot demand a chest: it checks that
-- a chest which is there is a closed one, and then opens one it creates itself. The spawners start
-- inactive, so a chest at every spot on every run would mean the roll is being skipped; the unit
-- tests ([spawner]) cover that part without chance.

local CHEST = 47
local OPEN = 39

local SPOTS =
{
	{ name = "Wake", x = -17.0, y = 1.3, z = -32.0 },
	{ name = "Cloister", x = -80.5, y = 5.5, z = 45.0 },
	{ name = "Crypt", x = -136.5, y = -2.8, z = -7.0 },
}

GM.Godmode(true)

local found = 0
for _, spot in ipairs(SPOTS) do
	GM.Worldport(1, spot.x, spot.y, spot.z, 0)
	GM.Godmode(true)
	Sleep(3000)

	local chest = FindNearestObjectByEntry(CHEST, spot.x, spot.y, spot.z)
	if chest then
		found = found + 1
		Assert(GetObjectState(chest) == 0, "an untouched chest should be closed at " .. spot.name)
	end
	Log("chest near " .. spot.name .. ": " .. tostring(chest ~= nil))
end
Log("chests seen: " .. found)

-- Open a chest of our own, away from the dungeon's creatures.
GM.Worldport(0, 312, 5.33, 552, 0)
Sleep(1000)
local chest = GM.CreateObject(CHEST, 0)
Assert(GetObjectState(chest) == 0, "the created chest should be closed")
Assert(CastSpellOnObject(OPEN, chest), "the generic Open spell should be accepted: the chest is unlocked")
Assert(WaitUntil(function() return GetObjectState(chest) == 1 end, 15000, "chest opened"),
	"opening the chest should lift its lid (state 1), cast result: " .. LastCastResult())

GM.DestroyObject(chest)
GM.Godmode(false)

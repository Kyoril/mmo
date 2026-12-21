-- e2e-own-character: tkc
-- e2e-timeout: 180
--
-- A map transfer hands the character from one world instance to the next through the realm's cached
-- copy. Everything the player changed since logging in has to survive that, twice in a row: a field
-- missing from the copy comes back with its login value.

local HAPPY = 7
local SIT = 4
local SIT_VARIANT = 11

local me = Me()
local homeX, homeY, homeZ = GetPosX(me), GetPosY(me), GetPosZ(me)

GM.LearnEmote(SIT_VARIANT)
DoEmote(HAPPY)
Assert(WaitUntil(function() return GetMoodEmote(me) == HAPPY end, 10000, "mood set"), "the mood should be Happy")
DoEmote(SIT)
Sleep(500)
CyclePose()
Assert(WaitUntil(function() return GetSitPoseEmote(me) == SIT_VARIANT end, 10000, "sit variant"),
	"/pose should select the unlocked sit variant")

local function Check(where)
	Assert(GetMoodEmote(Me()) == HAPPY, "the mood should survive the transfer to " .. where .. ", is " .. GetMoodEmote(Me()))
	Assert(GetSitPoseEmote(Me()) == SIT_VARIANT,
		"the sit pose should survive the transfer to " .. where .. ", is " .. GetSitPoseEmote(Me()))
end

-- The dungeon's creatures would kill the character, and the dead cannot pose.
GM.Godmode(true)

for round = 1, 2 do
	GM.Worldport(1, -17.0, 1.3, -32.0, 0)
	GM.Godmode(true)
	Sleep(3000)
	Check("the dungeon, round " .. round)

	GM.Worldport(0, homeX, homeY, homeZ, 0)
	Sleep(3000)
	Check("the first map, round " .. round)
end

-- The unlocked variant itself is still known: the pose cycles away from it and back to it.
Assert(IsAlive(Me()), "the character should be alive")
DoEmote(SIT)
Sleep(500)
CyclePose()
Assert(WaitUntil(function() return GetSitPoseEmote(Me()) == 0 end, 10000, "default sit pose"),
	"/pose should go back to the default sit pose")
CyclePose()
Assert(WaitUntil(function() return GetSitPoseEmote(Me()) == SIT_VARIANT end, 10000, "sit variant again"),
	"the unlocked sit variant should still be known after the transfers")
GM.Godmode(false)

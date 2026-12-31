-- e2e-own-character: tkc
-- e2e-timeout: 180
--
-- A map transfer hands the character from one world instance to the next through the realm's cached
-- copy. Everything the player changed since logging in has to survive that, twice in a row: a field
-- missing from the copy comes back with its login value.

local HAPPY = 7
local SIT = 4
local SLEEP = 5
local SIT_VARIANT = 15			-- the pose at a table: nobody knows it without learning it

local me = Me()
local homeX, homeY, homeZ = GetPosX(me), GetPosY(me), GetPosZ(me)

--- Changes the pose until this one is selected.
local function CycleTo(getPose, wanted, what)
	for _ = 1, 10 do
		local before = getPose(Me())
		if before == wanted then
			return
		end
		CyclePose()
		Assert(WaitUntil(function() return getPose(Me()) ~= before end, 10000, what), "/pose should change the " .. what)
	end
	Assert(false, "/pose should reach " .. what .. " " .. wanted)
end

GM.LearnEmote(SIT_VARIANT)
DoEmote(HAPPY)
Assert(WaitUntil(function() return GetMoodEmote(me) == HAPPY end, 10000, "mood set"), "the mood should be Happy")
DoEmote(SIT)
Sleep(500)
CycleTo(GetSitPoseEmote, SIT_VARIANT, "sit pose")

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
CycleTo(GetSitPoseEmote, 0, "sit pose")
CycleTo(GetSitPoseEmote, SIT_VARIANT, "sit pose")

-- Everybody can change the pose in every stand state, and all three selections survive a logout.
DoEmote(SIT)
Sleep(500)
CyclePose()
Assert(WaitUntil(function() return GetIdlePoseEmote(Me()) > 0 end, 10000, "idle pose"), "standing should have another pose")
DoEmote(SLEEP)
Sleep(500)
CyclePose()
Assert(WaitUntil(function() return GetSleepPoseEmote(Me()) > 0 end, 10000, "sleep pose"), "lying should have another pose")
local idlePose, sleepPose = GetIdlePoseEmote(Me()), GetSleepPoseEmote(Me())
GM.Godmode(false)

Assert(Relogin(), "the character should come back after a logout")
Assert(WaitUntil(function() return GetSitPoseEmote(Me()) == SIT_VARIANT end, 10000, "sit pose after the relog"),
	"the sit pose should survive a logout, is " .. GetSitPoseEmote(Me()))
Assert(GetIdlePoseEmote(Me()) == idlePose, "the idle pose should survive a logout, is " .. GetIdlePoseEmote(Me()))
Assert(GetSleepPoseEmote(Me()) == sleepPose, "the sleep pose should survive a logout, is " .. GetSleepPoseEmote(Me()))

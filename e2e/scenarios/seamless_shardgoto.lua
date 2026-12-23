-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-own-character: ssg
-- e2e-timeout: 240
--
-- When a change of the shard shows a loading screen: with the seamless change switched off, and when a game master goes
-- to another shard during a fight. Otherwise a game master changes at once without one, also while it steps off a ledge.

COMPANION = "Crowdssga"
dofile("e2e/shared/seamless.lua")

WaitForTwoShards()

-- ---------------------------------------------------------------------------------------------
-- Switched off. The switch belongs to the realm, so it is put back before anything can fail.
-- ---------------------------------------------------------------------------------------------

GM.SetSubsystem("SEAMLESS_SHARDS", false)
local isOff = WaitUntil(function() return not IsSubsystemAvailable("SEAMLESS_SHARDS") end, 10000, "the seamless change switched off")
if isOff then
	JoinGroup()
end
local isTogether = isOff and WaitUntil(function() return Sees(COMPANION) end, 30000, "the group together")
GM.SetSubsystem("SEAMLESS_SHARDS", true)
Assert(isTogether, "the group should come together with the seamless change switched off")
CheckSeamless(0, 1, "with the seamless change switched off")
CheckNodeWorks("after the loading screen")
LeaveParty()
Eventually(function() return IsSubsystemAvailable("SEAMLESS_SHARDS") end, 10000, "the seamless change switched on again")

-- ---------------------------------------------------------------------------------------------
-- There and back
-- ---------------------------------------------------------------------------------------------

for round = 1, 2 do
	local others = OtherShards()
	GM.GotoShard(others[1])
	Eventually(function() return GetShardChanges() == round end, 20000, "round " .. round .. ": the other shard")
	Assert(GM.GetShards().own == others[1], "round " .. round .. ": the character should be in the chosen shard")
	CheckSeamless(round, 1, "round " .. round)
	CheckNodeWorks("round " .. round)
end

-- ---------------------------------------------------------------------------------------------
-- The character steps off a ledge between the two nodes. It arrives falling, lands and walks on, and the new node
-- neither sets it back nor throws it out.
-- ---------------------------------------------------------------------------------------------

local homeX, homeY, homeZ = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())
SetConnectionDelay(0, 200)
OnNextSwitch("fall")
GM.GotoShard((OtherShards())[1])
Eventually(function() return GetShardChanges() == 3 end, 30000, "the change")
SetConnectionDelay(0, 0)
Assert(WaitUntilLanded(10), "the character should land")
Assert(math.abs(GetPosX(Me()) - homeX) < 2 and math.abs(GetPosZ(Me()) - homeZ) < 2, "the character should not have been set back")
Assert(MoveTo(homeX + 12, homeY, homeZ, 15000), "the character should walk on")
Sleep(1000)
Assert(math.abs(GetPosX(Me()) - homeX - 12) < 2, "the walk should stand")
CheckSeamless(3, 1, "after the ledge")
CheckNodeWorks("after the ledge")

-- ---------------------------------------------------------------------------------------------
-- During a fight
-- ---------------------------------------------------------------------------------------------

local others, own = OtherShards()
local bandit = StartFight()
GM.GotoShard(others[1])
Eventually(function() return GetLoadingScreens() == 2 and UnitExists(Me()) and GM.GetShards().own == others[1] end, 30000, "the other shard with a loading screen")
CheckSeamless(3, 2, "during a fight")
CheckNodeWorks("after the loading screen")

-- The bandit stayed behind in the other shard. Left there, it attacks the players of later scenarios, and a
-- fight holds up their change of the shard.
GM.GotoShard(own)
Eventually(function() return UnitExists(bandit) and GM.GetShards().own == own end, 30000, "the shard of the bandit")
GM.DestroyMonster(bandit)
Eventually(function() return not UnitExists(bandit) end, 10000, "the end of the bandit")

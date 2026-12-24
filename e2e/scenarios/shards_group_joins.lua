-- e2e-stack: shards
-- e2e-companions: 1 shards_group
-- e2e-class: 3
-- e2e-own-character: sg
-- e2e-timeout: 240
--
-- Two players at the same spot in different shards, which run on different world nodes, do not see
-- each other. Joining a group brings the new member to the shard of the group, but not during combat.
-- The move is a change of the world node, so everything the character has must come along.
--
-- Class 3 (acolyte), because it has a pet.

local COMPANION = "Crowdsga"
local TRAINING_DUMMY = 40
local BANKER = 54
local SUMMON_DUSKLING = 302
local DUSKLING_PET = 1
local CALL_OF_THE_WATCH = 250
local ELIXIR_OF_MIGHT = 40
local HAPPY = 7
local SIT = 4
local SIT_VARIANT = 11
local ITEM = 1
local ITEM_COUNT = 3
local IN_COMBAT = 0x1

local function Eventually(condition, timeoutMs, what)
	Assert(WaitUntil(condition, timeoutMs, what), "expected: " .. what)
end

local function InCombat()
	return (GetUnitFlags(Me()) & IN_COMBAT) ~= 0
end

local function SeesCompanion()
	return FindUnitByName(COMPANION) ~= nil
end

local function ShardsOfMap(mapId)
	local result = {}
	for _, shard in ipairs(GM.GetShards().shards) do
		if shard.map == mapId then
			result[#result + 1] = shard
		end
	end
	return result
end

GM.Godmode(true)

-- Asks the realm for the own name, which comes with no spawn packet.
Assert(WaitUntil(function()
	FindUnitByName("")
	return GetName(Me()) ~= ""
end, 10000, "own name"), "the character should learn its own name")
local myName = GetName(Me())

-- ---------------------------------------------------------------------------------------------
-- Apart
-- ---------------------------------------------------------------------------------------------

local shards = {}
Eventually(function()
	shards = ShardsOfMap(0)
	return #shards == 2 and shards[1].players == 1 and shards[2].players == 1
end, 30000, "two shards of map 0 with one player each")
Assert(shards[1].node ~= shards[2].node, "the shards should run on different world nodes")
Sleep(2000)
Assert(not SeesCompanion(), "players in different shards should not see each other")
local firstShard = GM.GetShards().own

-- ---------------------------------------------------------------------------------------------
-- What has to come along
-- ---------------------------------------------------------------------------------------------

GM.GiveMoney(5000)
local banker = GM.CreateMonster(BANKER)
local slotsBefore = GetBankBagSlotCount()
Eventually(function() return GetMoney() >= 5000 end, 10000, "money")
BuyBankBagSlot(banker)
Eventually(function() return GetBankBagSlotCount() == slotsBefore + 1 end, 10000, "a bank bag slot bought")
GM.DestroyMonster(banker)

GM.ClearInventory()
GM.AddItem(ITEM, ITEM_COUNT)
Eventually(function() return GetItemCount(ITEM) == ITEM_COUNT end, 10000, "items in the backpack")

GM.PetAdd(DUSKLING_PET)
GM.LearnSpell(SUMMON_DUSKLING)
GM.LearnSpell(ELIXIR_OF_MIGHT)
Eventually(function() return HasSpell(SUMMON_DUSKLING) and HasSpell(ELIXIR_OF_MIGHT) end, 10000, "spells learned")

local function Cast(spellId)
	-- The realm stores a new pet asynchronously, so the first tries may come too early.
	Eventually(function()
		GM.ResetCooldowns()
		GM.RestorePower()
		CastSpell(spellId, Me())
		WaitUntil(function()
			local result = LastCastResult()
			return result == "ok" or result:find("failed") ~= nil
		end, 15000, "cast resolves")
		return LastCastResult() == "ok"
	end, 30000, "a successful cast of spell " .. spellId)
end

Cast(SUMMON_DUSKLING)
Eventually(function() return GetPet() ~= nil and UnitExists(GetPet()) end, 10000, "the pet")
local petName = GetPetName()

Cast(ELIXIR_OF_MIGHT)
Eventually(function() return HasAura(Me(), ELIXIR_OF_MIGHT) end, 10000, "the aura")

GM.LearnEmote(SIT_VARIANT)
DoEmote(HAPPY)
Eventually(function() return GetMoodEmote(Me()) == HAPPY end, 10000, "the mood")
DoEmote(SIT)
Sleep(500)
CyclePose()
Eventually(function() return GetSitPoseEmote(Me()) == SIT_VARIANT end, 10000, "the sit pose")
DoEmote(SIT)

-- Last, because the other casts reset the cooldowns.
Cast(CALL_OF_THE_WATCH)
Eventually(function() return IsSpellOnCooldown(CALL_OF_THE_WATCH) end, 10000, "the cooldown")

local money = GetMoney()

local function CheckCharacter(where)
	Assert(GetItemCount(ITEM) == ITEM_COUNT, where .. ": the items should be there, got " .. GetItemCount(ITEM))
	Assert(GetMoney() == money, where .. ": the money should be the same, got " .. GetMoney())
	Assert(GetBankBagSlotCount() == slotsBefore + 1, where .. ": the bank bag slot should be there")
	Assert(HasAura(Me(), ELIXIR_OF_MIGHT), where .. ": the aura should be there")
	Eventually(function() return IsSpellOnCooldown(CALL_OF_THE_WATCH) end, 5000, where .. ": the cooldown still runs")
	Assert(GetMoodEmote(Me()) == HAPPY, where .. ": the mood should be the same")
	Assert(GetSitPoseEmote(Me()) == SIT_VARIANT, where .. ": the sit pose should be the same")
	Eventually(function() return GetPet() ~= nil and UnitExists(GetPet()) end, 10000, where .. ": the pet is there")
	Assert(GetPetName() == petName, where .. ": it should be the same pet")
end

CheckCharacter("before the move")

-- ---------------------------------------------------------------------------------------------
-- The group waits for the end of the combat
-- ---------------------------------------------------------------------------------------------

local dummy = GM.CreateMonster(TRAINING_DUMMY)
GM.Worldport(0, GetPosX(Me()) + 3, GetPosY(Me()), GetPosZ(Me()), 0)
TargetUnit(dummy)
FaceUnit(dummy)
StartAttack(dummy)
Eventually(InCombat, 15000, "combat")

SendChat(myName, "whisper", COMPANION)
Eventually(HasPendingPartyInvitation, 10000, "an invitation from the other shard")
AcceptPartyInvitation()
Eventually(IsInParty, 10000, "the party")

SendChat("you there", "party")
Eventually(function() return GetLastPartyChat() == "I hear you there" end, 10000, "party chat between the shards")

for _ = 1, 10 do
	Sleep(500)
	Assert(InCombat(), "the fight should still be going on")
	Assert(GM.GetShards().own == firstShard, "nobody should be moved during combat")
end

local cooldownBefore = GetSpellCooldownRemaining(CALL_OF_THE_WATCH)
local x, z = GetPosX(Me()), GetPosZ(Me())

StopAttack()
TargetUnit("0x0")
GM.DestroyMonster(dummy)
Eventually(function() return not InCombat() end, 20000, "the end of the combat")
Eventually(SeesCompanion, 15000, "the group together within 15 s")

-- ---------------------------------------------------------------------------------------------
-- Together
-- ---------------------------------------------------------------------------------------------

local groupShard = GM.GetShards().own
Assert(groupShard ~= firstShard, "the new member should be in the shard of the group")
Assert(math.abs(GetPosX(Me()) - x) < 2 and math.abs(GetPosZ(Me()) - z) < 2, "the character should stand where it stood")
Assert(IsInParty(), "the character should still be in the party")
CheckCharacter("after the move")
Assert(GetSpellCooldownRemaining(CALL_OF_THE_WATCH) < cooldownBefore, "the cooldown should have gone on")

ExpectDisconnect()
Assert(LoginElsewhere(15000), "a second login should be accepted")
Eventually(IsDisconnected, 15000, "the first session is kicked")
Assert(Reconnect(60000), "the character should get back into the world")
Assert(GM.GetShards().own == groupShard, "a relog should lead back to the same shard")
Eventually(SeesCompanion, 15000, "the companion after the relog")
CheckCharacter("after the relog")

LeaveParty()
GM.Godmode(false)

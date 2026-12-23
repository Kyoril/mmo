-- e2e-stack: direct
-- e2e-companions: 1 seamless
-- e2e-class: 3
-- e2e-own-character: gj
-- e2e-timeout: 240
--
-- A walking player joins a group whose world is another shard and gets there without a loading screen.
-- Everything the character has must be the same afterwards. Later a game master changes the shard sitting.
-- 
-- Class 3 (acolyte), because it has a pet.

COMPANION = "Crowdgja"
dofile("e2e/shared/seamless.lua")

local BANKER = 54
local SUMMON_DUSKLING = 302
local DUSKLING_PET = 1
local CALL_OF_THE_WATCH = 250
local ELIXIR_OF_MIGHT = 40
local MIGHT = 5
local FORTITUDE = 7
local STAGE_POINTS = 5			-- the first stage of Fortitude: +5 % maximum health
local HAPPY = 7
local SIT = 4
local SITTING = 1
local ITEM = 1
local ITEM_COUNT = 3
local GLIDER_ITEM = 181
local QUEST = 41

WaitForTwoShards()

GM.GiveMoney(5000)
local banker = GM.CreateMonster(BANKER)
local slots = GetBankBagSlotCount() + 1
Eventually(function() return GetMoney() >= 5000 end, 10000, "money")
BuyBankBagSlot(banker)
Eventually(function() return GetBankBagSlotCount() == slots end, 10000, "a bank bag slot bought")
GM.DestroyMonster(banker)

GM.ClearInventory()
GM.AddItem(GLIDER_ITEM, 1)
Eventually(function() return GetItemCount(GLIDER_ITEM) > 0 end, 10000, "the glider")
EquipFromBackpack()
Eventually(function() return GetMaxVigor() > 0 end, 10000, "Vigor")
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
DoEmote(HAPPY)
Eventually(function() return GetMoodEmote(Me()) == HAPPY end, 10000, "the mood")

-- Vigor below its maximum, so that a fresh one would show.
local x, y, z = GetPosX(Me()), GetPosY(Me()), GetPosZ(Me())
GM.Worldport(0, x, y + 15, z, 0)
Sleep(500)
SetLandingHeight(y)
Assert(Jump(), "the character should jump")
Sleep(300)
Assert(OpenGlider(), "the glider should open")
Assert(WaitUntilLanded(30), "the character should land")

Cast(CALL_OF_THE_WATCH)
Eventually(function() return IsSpellOnCooldown(CALL_OF_THE_WATCH) end, 10000, "the cooldown")

-- The stage bonus is no stored aura: the new node has to give it again, before the health is set.
TargetUnit("0x0")
GM.LevelUp(4)
Eventually(function() return GetAvailableAttributePoints() >= 13 end, 10000, "attribute points")
local healthBefore
for points = 1, STAGE_POINTS do
	healthBefore = GetMaxHealth(Me())
	AddAttributePoint(FORTITUDE)
	Eventually(function() return GetAssignedAttributePoints(FORTITUDE) == points end, 10000, points .. " points in Fortitude")
	Sleep(300)
end
Assert(GetMaxHealth(Me()) >= healthBefore * 1.05, "the stage should raise the maximum health, " .. healthBefore .. " -> " .. GetMaxHealth(Me()))
GM.Heal()
Eventually(function() return GetHealth(Me()) == GetMaxHealth(Me()) end, 10000, "full health")

local money, maxHealth, might = GetMoney(), GetMaxHealth(Me()), GetAttribute(Me(), MIGHT)

local function CheckCharacter(where)
	Assert(GetItemCount(ITEM) == ITEM_COUNT, where .. ": the items should be there, got " .. GetItemCount(ITEM))
	Assert(GetMoney() == money, where .. ": the money should be the same, got " .. GetMoney())
	Assert(GetMaxHealth(Me()) == maxHealth, where .. ": the maximum health should be the same, got " .. GetMaxHealth(Me()))
	Assert(GetAssignedAttributePoints(FORTITUDE) == STAGE_POINTS, where .. ": the assigned points should be the same, got " .. GetAssignedAttributePoints(FORTITUDE))
	Assert(GetHealth(Me()) == maxHealth, where .. ": health should be full, is " .. GetHealth(Me()) .. " of " .. maxHealth)
	Assert(GetAttribute(Me(), MIGHT) == might, where .. ": Might should be the same, got " .. GetAttribute(Me(), MIGHT))
	Assert(GetBankBagSlotCount() == slots, where .. ": the bank bag slot should be there")
	Assert(HasAura(Me(), ELIXIR_OF_MIGHT), where .. ": the aura should be there")
	Eventually(function() return IsSpellOnCooldown(CALL_OF_THE_WATCH) end, 5000, where .. ": the cooldown still runs")
	Assert(GetMoodEmote(Me()) == HAPPY, where .. ": the mood should be the same")
	Eventually(function() return GetPet() ~= nil and UnitExists(GetPet()) end, 10000, where .. ": the pet is there")
	Assert(GetPetName() == petName, where .. ": it should be the same pet")
	Eventually(function() return GetMaxVigor() > 0 end, 10000, where .. ": the glider should still be worn")
end

-- What the new node sent first. Later, regeneration could have filled up lost health.
local function CheckArrival(where)
	Assert(ArrivalMaxHealth() == maxHealth, where .. ": the maximum health should be " .. maxHealth .. " at first sight, was " .. ArrivalMaxHealth())
	Assert(ArrivalHealth() == maxHealth, where .. ": health should be full at first sight, was " .. ArrivalHealth() .. " of " .. maxHealth)
end

CheckCharacter("before the change")

-- ---------------------------------------------------------------------------------------------
-- Walking
-- ---------------------------------------------------------------------------------------------

local startX, startZ = GetPosX(Me()), GetPosZ(Me())
local cooldown = GetSpellCooldownRemaining(CALL_OF_THE_WATCH)
JoinGroup()
for _ = 1, 3 do
	Assert(MoveTo(startX + 12, y, startZ, 15000), "the character should walk on during the change")
	Assert(MoveTo(startX, y, startZ, 15000), "the character should walk back")
end
Eventually(function() return Sees(COMPANION) end, 15000, "the group together")
CheckSeamless(1, 0, "after joining")
Log("the change took " .. LastShardChangeMs() .. " ms")
Assert(LastShardChangeMs() < 1000 + 4 * 300, "the change should be quick, took " .. LastShardChangeMs())
Assert(ArrivalMaxVigor() > 0, "the character should be complete, with its items, from the first packet on")
Assert(IsInParty(), "the character should be in the party")
CheckArrival("after the change")
CheckCharacter("after the change")
Assert(GetSpellCooldownRemaining(CALL_OF_THE_WATCH) < cooldown, "the cooldown should have gone on")
Assert(#OtherShards() <= 1, "there should be no third shard")
CheckNodeWorks("after the change")
money = GetMoney()

-- ---------------------------------------------------------------------------------------------
-- Sitting
-- ---------------------------------------------------------------------------------------------

LeaveParty()
Eventually(function() return not IsInParty() end, 10000, "no party")
Tell(COMPANION, "leave")
DoEmote(SIT)
Eventually(function() return GetStandState(Me()) == SITTING end, 10000, "the character sitting")
local others = OtherShards()
if #others == 1 then
	local vigor = GetVigor()
	GM.GotoShard(others[1])
	Eventually(function() return GetShardChanges() == 2 end, 20000, "the second change")
	Assert(GetStandState(Me()) == SITTING, "the character should still sit, its state is " .. GetStandState(Me()))
	Assert(GetVigor() >= vigor and GetVigor() <= GetMaxVigor(), "the Vigor should come along, is " .. GetVigor() .. " after " .. vigor)
	CheckSeamless(2, 0, "after the second change")
	CheckArrival("after the second change")
	CheckCharacter("after the second change")
end

Assert(Relogin(), "the character should come back after a logout")
-- Checked in the moment the maximum is there, see CheckArrival.
Eventually(function() return GetMaxHealth(Me()) == maxHealth end, 5000, "the maximum health after a relog")
Assert(GetHealth(Me()) == maxHealth, "health should be full after a relog, is " .. GetHealth(Me()) .. " of " .. maxHealth)
CheckCharacter("after a relog")
GM.Godmode(false)

-- e2e-class: 3
-- e2e-own-character: sh
-- e2e-timeout: 300
--
-- Persistent pets: the acolyte's Duskling (pet entry 1, creature 122).
--
-- GM.PetAdd stores the duskling, the way Malrik Duskwright's Bind Duskling does at the end of the
-- acolyte's quest line (acolyte_shadow_binding.lua covers that path); Summon Duskling calls it. The scenario checks what
-- needs the realm's database: dismissing and summoning it again brings back the same pet (guid, name,
-- level), and a rename survives a relog, after which a pet that was out comes back with its owner.
-- Follow, assist and the class lock are unit tests (persistent_pet_test.cpp, pet_ai_test.cpp).
--
-- Own character: it binds a duskling. Acolyte = class 3.

local SUMMON_SHADOW = 302
local DISMISS_SHADOW = 303
local GLOOM_DART = 304
local SHADE_PET = 1
local PET_RESULT_INVALID_NAME = 9
local NEW_NAME = "Duskmoth"

local me = Me()

-- Waits until a cast request has resolved and returns LastCastResult.
local function CastResult(spellId, target)
	GM.ResetCooldowns()
	GM.RestorePower()
	CastSpell(spellId, target)
	Assert(WaitUntil(function()
		local result = LastCastResult()
		return result == "ok" or result:find("failed") ~= nil
	end, 15000, "cast " .. spellId .. " resolves"), "the cast of " .. spellId .. " should resolve")
	return LastCastResult()
end

-- Summons the duskling and returns its guid once it is in the world.
local function Summon(what)
	local result = CastResult(SUMMON_SHADOW, me)
	Assert(result == "ok", what .. ": Summon Duskling should be cast, got " .. result)
	Assert(WaitUntil(function() return GetPet() ~= nil and UnitExists(GetPet()) end, 10000, what .. ": duskling appears"),
		what .. ": the duskling should appear")
	local pet = GetPet()
	Assert(GetOwner(pet) == me, what .. ": the duskling should be owned by the character")
	Assert(GetPetEntry() == SHADE_PET, what .. ": PetSpells should name pet entry 1, got " .. GetPetEntry())
	return pet
end

local function Dismissed(pet, what)
	Assert(WaitUntil(function() return GetPet() == nil end, 10000, what .. ": pet state cleared"),
		what .. ": the client should be told there is no pet any more")
	Assert(WaitUntil(function() return not UnitExists(pet) end, 10000, what .. ": duskling leaves"),
		what .. ": the duskling should leave the world")
end

-- ---------------------------------------------------------------------------------------------
-- Bind and summon
-- ---------------------------------------------------------------------------------------------

-- A rerun of this scenario (the runner retries infrastructure failures) finds the duskling of the
-- first attempt: remove it, so the scenario starts from a character without one.
TargetUnit("0x0")
GM.PetRemove(SHADE_PET)
Sleep(500)
Assert(GetPet() == nil, "the acolyte has no pet out")
GM.PetAdd(SHADE_PET)
GM.LearnSpell(SUMMON_SHADOW)
GM.LearnSpell(DISMISS_SHADOW)
Assert(WaitUntil(function() return HasSpell(SUMMON_SHADOW) and HasSpell(DISMISS_SHADOW) end, 10000, "summon spells learned"),
	"Summon Duskling and Dismiss Duskling should be learned")

-- The realm creates the stored pet asynchronously; the summon succeeds once it exists.
local pet = nil
Assert(WaitUntil(function()
	local result = CastResult(SUMMON_SHADOW, me)
	return result == "ok"
end, 20000, "stored duskling summonable"), "Summon Duskling should succeed once the bound duskling is stored")
Assert(WaitUntil(function() return GetPet() ~= nil and UnitExists(GetPet()) end, 10000, "duskling appears"),
	"the duskling should appear")
pet = GetPet()
Assert(GetOwner(pet) == me, "the duskling should be owned by the character")
Assert(GetPetEntry() == SHADE_PET, "PetSpells should name pet entry 1")
Assert(PetKnowsSpell(GLOOM_DART), "the duskling should know its default spell Gloom Dart")

local petName = GetPetName()
local petLevel = GetLevel(pet)
Assert(petName ~= "", "the duskling should have a name")
Assert(petLevel >= 1, "the duskling should have a level")
Log("Summoned " .. petName .. " (" .. pet .. "), level " .. petLevel)

-- ---------------------------------------------------------------------------------------------
-- Dismiss and summon again: the same pet comes back
-- ---------------------------------------------------------------------------------------------

local dismiss = CastResult(DISMISS_SHADOW, me)
Assert(dismiss == "ok", "Dismiss Duskling should be cast, got " .. dismiss)
Dismissed(pet, "dismiss")

local again = Summon("resummon")
Assert(again == pet, "the resummoned duskling should be the same pet (guid " .. pet .. ", got " .. again .. ")")
Assert(GetPetName() == petName, "the resummoned duskling should keep its name " .. petName .. ", got " .. GetPetName())
Assert(GetLevel(again) == petLevel, "the resummoned duskling should keep its level " .. petLevel .. ", got " .. GetLevel(again))

-- ---------------------------------------------------------------------------------------------
-- Rename
-- ---------------------------------------------------------------------------------------------

ClearLastPetResult()
PetRename("Bad1")
Assert(WaitUntil(function() return LastPetResult() == PET_RESULT_INVALID_NAME end, 10000, "invalid name refused"),
	"a pet name with a digit should be refused with InvalidName, got " .. LastPetResult())
Assert(GetPetName() == petName, "a refused rename should not change the name")

PetRename(string.lower(NEW_NAME))
Assert(WaitUntil(function() return GetPetName() == NEW_NAME end, 10000, "renamed"),
	"the duskling should be renamed (normalized to " .. NEW_NAME .. "), is " .. GetPetName())

-- ---------------------------------------------------------------------------------------------
-- Relog: the summoned duskling comes back with its owner, still renamed
-- ---------------------------------------------------------------------------------------------

local petBeforeRelog = pet
ExpectDisconnect()
Assert(LoginElsewhere(15000), "second login should be accepted")
Assert(WaitUntil(function() return IsDisconnected() end, 15000, "session displaced"), "first session should be kicked")
Assert(Reconnect(30000), "should log back into the world")
me = Me()

Assert(WaitUntil(function() return GetPet() ~= nil and UnitExists(GetPet()) end, 15000, "duskling back after relog"),
	"the duskling that was out at logout should come back with its owner")
pet = GetPet()
Assert(pet == petBeforeRelog, "the returning duskling should be the same pet (guid " .. petBeforeRelog .. ", got " .. pet .. ")")
Assert(GetOwner(pet) == me, "the returning duskling should be owned by the character")
Assert(GetPetName() == NEW_NAME, "the duskling should keep its new name over a relog, is " .. GetPetName())
Assert(GetLevel(pet) == petLevel, "the duskling should keep its level over a relog")

-- Leave the character as it started for a rerun: no pet out.
local cleanup = CastResult(DISMISS_SHADOW, me)
Assert(cleanup == "ok", "Dismiss Duskling should be cast at the end, got " .. cleanup)
Dismissed(pet, "cleanup")
Log("Persistent duskling: resummon, rename and relog verified")

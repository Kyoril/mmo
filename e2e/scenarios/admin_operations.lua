-- e2e-timeout: 150
-- e2e-own-character: adm
-- e2e-companions: 1 admin_target

-- What an admin does to characters and accounts of players who are in the world. Needs all three servers and the database: the
-- login server tells the realm which account is gone, the realm has the player removed from the world node and waits until it
-- saved, and only MySQL can say that nothing is left.

dofile("e2e/shared/seamless.lua")
dofile("e2e/shared/rest.lua")

local COMPANION = "Crowdadma"
local NEW_NAME, NEW_NAME_IN_FORM = "Jürgen", "J%C3%BCrgen"

local function Characters(state, account)
	return Rest("/characters?state=" .. state .. "&" .. account)
end

Eventually(function() return Sees(COMPANION) end, 60000, "the companion")
local guid = FindUnitByName(COMPANION)
local whispers = GetWhisperCount()
Tell(COMPANION, OwnName())
Eventually(function() return GetWhisperCount() > whispers end, 15000, "the companion is ready")

local found = Rest("/characters?name=" .. COMPANION)
local id, account = found:match('"id":%s*(%d+)'), found:match('"account":%s*(%d+)')
Assert(id and account, "the realm should list the companion")
Assert(found:find('"online":%s*true'), "the companion should be online")

-- 1. A new name while the character is in the world. This client knew the old one.
Assert(Rest("/rename-character", "id=" .. id .. "&name=" .. OwnName()):find("NAME_IN_USE"), "the own name should be taken")
Assert(Rest("/rename-character", "id=" .. id .. "&name=" .. NEW_NAME_IN_FORM):find("SUCCESS"), "the companion should get a new name")
Eventually(function() return GetKnownName(guid) == NEW_NAME end, 10000, "the new name")
Eventually(function() return GetWhisperCount() > whispers + 1 end, 60000, "the companion is back")
Assert(GetLastWhisper() == "character_changed", "the companion should know why it was kicked, it says: " .. GetLastWhisper())

-- 2. Deleted as by the player, and back again.
local byAccount = "account=" .. account
Assert(Rest("/delete-character", "id=" .. id):find("SUCCESS"), "the renamed character should be deleted")
Assert(Characters("deleted", byAccount):find(NEW_NAME, 1, true), "it should be among the deleted ones")
Assert(Rest("/restore-character", "id=" .. id):find("SUCCESS"), "it should be restored")
local active = Characters("active", byAccount)
Assert(active:find(NEW_NAME, 1, true) and active:find(COMPANION, 1, true), "the account should have both characters")
Assert(Rest("/delete-character", "id=" .. id):find("SUCCESS"), "it should be deleted again")

-- 3. The account is deleted while its other character is in the world.
local name = LoginRest("/accounts?ids=" .. account):match('"username":%s*"([^"]+)"')
Assert(name, "the login server should know the account")
Assert(LoginRest("/delete-account", "id=" .. name):find("SUCCESS"), "the account should be deleted")
Eventually(function()
	return Characters("active", byAccount):find('"total":%s*0') and Characters("deleted", byAccount):find('"total":%s*0')
end, 30000, "no character of the account is left")
Assert(Rest("/account-deletions"):find('"ok"'), "the realm should be done")
Assert(not Sees(COMPANION), "the companion should be gone from the world")

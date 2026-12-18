-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- Game data for the windows that are empty in the other scenarios (bank, mail, vendor, trainer, trade,
-- loot, crafting, talents, auras, damage meter). Shows the vendor; use the live app's "lua" command to
-- open another one, e.g. ui_test.ps1 cmd "lua ShowUIPanel(TrainerFrame)" "screenshot trainer.png".
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")

local itemIcons = { "acolyte_robe_icon", "acolyte_staff_icon", "arcane_cord_icon", "ashen_quarterstaff_icon",
	"belt_of_sanctity_icon", "berserker_ring_icon", "boots_of_the_templar_icon", "cadet_shield_icon" }
local itemNames = { "Acolyte Robe", "Acolyte Staff", "Arcane Cord", "Ashen Quarterstaff", "Belt of Sanctity",
	"Berserker Ring", "Boots of the Templar", "Cadet's Shield" }
local spellIcons = { "S_Fireball", "T_Icon_Fire_02", "S_FireNova", "T_Icon_Fire_01", "T_Icon_Fire_03", "T_Icon_Fire_04", "T_Icon_Fire_05", "T_Icon_Fire_06" }

local function itemIcon(index) return "Interface/Icons/Items/" .. itemIcons[index % 8 + 1] .. ".htex" end
local function spellIcon(index) return "Interface/Icons/Spells/" .. spellIcons[index % 8 + 1] .. ".htex" end
local function itemInfo(index)
	local info = { id = index + 1, name = itemNames[index % 8 + 1], quality = index % 5 }
	function info:GetIcon() return itemIcon(index) end
	function info:GetName() return info.name end
	function info:GetQuality() return info.quality end
	return info
end

function GetVendorNumItems() return 18 end
function GetVendorItemInfo(index) return itemInfo(index), itemIcon(index), 1234 * (index + 1), index == 2 and 5 or 1 end
function GetVendorNumBuybackItems() return 0 end

function GetTrainerTitle() return "Fire magic" end
function IsTrainerClassTrainer() return true end
function GetNumTrainerSpells() return 8 end
function GetTrainerSpellInfo(index) return index + 1, "Fireball " .. (index + 1), spellIcon(index), 250 * (index + 1), index == 2 end
function GetTrainerSpellReqLevel(index) return index * 2 end
function GetTrainerSpellRequiredTalent() return "", true end
function GetTrainerSpellReqSkill() return 0, 0, "" end
function GetSpellDescription() return "Hurls a ball of fire at the target." end
gameData = gameData or {}
gameData.spells = { GetById = function(self, id) return { id = id, name = "Fireball", icon = spellIcon(id) } end }

function GetNumLootItems() return 4 end
function GetLootSlotType(slot) return slot == 4 and LOOT_SLOT_LOCKED or LOOT_SLOT_ALLOW_LOOT end
function LootSlotIsItem(slot) return slot > 1 end
function LootSlotIsCoin(slot) return slot == 1 end
function GetLootSlotInfo(slot) return itemIcon(slot), itemNames[slot], slot == 3 and 4 or 1 end
function GetLootSlotItem(slot) return itemInfo(slot) end
function IsLootMaster() return false end
function CloseLoot() end

local mails = {
	{ senderName = "Auctioneer Grimm", subject = "Your sale", body = "The robe found a buyer.", money = 5230, read = false },
	{ senderName = "Maeve", subject = "Cloth for the guild", body = "As promised.", money = 0, read = true },
	{ senderName = "Tobin", subject = "Thank you!", body = "See you at the waypost.", money = 0, read = true },
}
function GetNumMails() return #mails end
function GetMailInfo(index) return mails[index + 1] end
function GetMailNumAttachments() return 1 end
function GetMailAttachmentItem() return itemInfo(3) end
function GetMailAttachmentCount() return 1 end

function GetTradeMoney() return 12345 end
function GetTradeItemCount() return 1 end

function HasProfessions() return true end
function GetProfessions()
	return {
		{ skillId = 1, name = "Tailoring", icon = itemIcon(0), value = 64, max = 75 },
		{ skillId = 2, name = "Cooking", icon = itemIcon(2), value = 75, max = 75 },
	}
end
function GetProfessionCategories() return { { id = 1, name = "Cloth armor" }, { id = 2, name = "Bags" } } end
function GetRecipes()
	local recipes = {}
	for i = 1, 8 do
		recipes[i] = { spellId = i, name = itemNames[i], icon = itemIcon(i - 1), category = i < 6 and 1 or 2, resultItemId = i, resultCount = 1,
			difficulty = ({ "orange", "yellow", "green", "grey" })[i % 4 + 1], reagents = { { itemId = 3, count = 4 }, { itemId = 5, count = 1 } } }
	end
	return recipes
end
function GetCachedItemInfo(id) return itemInfo(id - 1) end
function GetItemCount() return 9 end

function GetNumTalentTabs() return 2 end
function GetTalentTabInfo(index)
	return { name = index == 0 and "Fire" or "Frost", icon = spellIcon(index), background = "", canvasWidth = 1600, canvasHeight = 1000,
		initialZoom = 1, hasHub = true, hubX = 800, hubY = 500 }
end
function GetNumTalentTabLabels() return 0 end
function GetNumTalents() return 6 end
function GetTalentInfo(tab, index)
	local angle = index * math.pi / 3
	return { id = index + 1, icon = spellIcon(index), rank = index % 3, maxRank = 2, canLearn = index % 2 == 0, requiredPoints = 0, nodeScale = 1,
		placeholder = false, accentColor = "", positionX = 800 + 330 * math.cos(angle), positionY = 500 + 330 * math.sin(angle) }
end
function GetNumTalentPrerequisites() return 0 end
function GetTalentPointsSpentInTab() return 3 end

local function aura(index, negative)
	return {
		IsExpired = function() return false end, IsNegative = function() return negative end, CanExpire = function() return true end,
		GetDuration = function() return 90000 end, GetStackCount = function() return index end,
		GetSpell = function() return { id = index, name = "Aura", icon = spellIcon(index) } end,
		GetIcon = function() return spellIcon(index) end,
	}
end
UiTest.data.units.player.auras = { aura(1, false), aura(2, false), aura(3, true) }
UiTest.FireEvent("PLAYER_AURA_UPDATE")

UiTest.data.units.target.name = "Merchant Elsbeth"
UiTest.data.units.target.friendly = true
VendorFrame_Show(VendorFrame)

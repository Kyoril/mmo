-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
-- The inventory window with items of the shipped game data. The inventory_* scenarios load this and call
-- UiTest.ShowInventory with what the character owns.
dofile(UiTest.scenarioDir .. "bluegold_fixture.lua")
UiTest.data.units.target = nil
UiTest.FireEvent("PLAYER_TARGET_CHANGED")

local BAG_ICONS = { [2] = "Tex_container_02_b", [6] = "Tex_container_07_b", [8] = "Tex_container_09_b" }

-- name (German), icon, quality, size of the stack
local OWN_ITEMS = {
	{ "Kleiner Trank", "T_Inv_Misc_Potion_A_01", 1, 5 }, { "Geringer Mana-Trank", "T_Inv_Misc_Potion_A_02", 1, 3 },
	{ "Orangensaft", "orange_juice_icon", 1, 12 }, { "Zähes Dörrfleisch", "Tex_meat_10_b", 1, 20 },
	{ "Schriftrolle des Sanctuary-Rückrufs", "Tex_recipes_01_b", 2, 1 }, { "Berserker-Ring", "berserker_ring_icon", 3, 1 },
	{ "Pfadhüterwams", "trailwarden_jerkin_icon", 2, 1 }, { "Aschenzahn-Axt", "cinderfang_axe_icon", 3, 1 },
	{ "Leinentuch", "Tex_cloth_12_b", 1, 17 }, { "Kupfererz", "Tex_stone_07_b", 1, 9 },
	{ "Scharfer Wolfszahn", "sharp_wolf_fang_icon", 0, 4 }, { "Räudiges Fellbüschel", "mangy_fur_clump_icon", 0, 7 },
	{ "Königsstraßenpike", "kingsroad_pike_icon", 2, 1 }, { "Elixier der Macht", "Tex_reagent_06_b", 1, 2 },
	{ "Wolfsfleisch", "wolf_meat_icon", 1, 14 }, { "Helm der Flusswacht", "riverguard_helm_icon", 2, 1 },
	{ "Umhang der strahlenden Hingabe", "cloak_of_radiant_devotion_icon", 3, 1 }, { "Kadettenschild", "cadet_shield_icon", 2, 1 },
	{ "Grobes Garn", "Tex_cloth_11_b", 1, 6 }, { "Windrauschtrank", "windrush_potion_icon", 1, 2 },
	{ "Moorpirscherstiefel", "mirestalker_boots_icon", 2, 1 }, { "Mantel des ungelesenen Namens", "mantle_of_the_unread_name_icon", 4, 1 },
	{ "Krähenfeder", "crow_feather_icon", 0, 11 }, { "Trank der Verjüngung", "potion_of_rejuvenation_icon", 2, 1 },
	{ "Expeditions-Streitkolben", "expedition_quartermace_icon", 2, 1 }, { "Ring des Beschützers", "ring_of_the_protector_icon", 3, 1 },
	{ "Haven-Handgelenkschützer", "haven_wristguards_icon", 2, 1 }, { "Weiches Hirschfell", "soft_deer_hide_icon", 1, 8 },
}
local REALM_ITEMS = {
	{ "Kupferbarren", "Tex_ingots_10_b", 1, 20 }, { "Kupferbarren", "Tex_ingots_10_b", 1, 13 },
	{ "Leinenstoffballen", "Tex_cloth_12_b", 1, 20 }, { "Fuchspelz", "fox_pelt_icon", 1, 16 },
	{ "Trank der Durchsichtigkeit", "potion_of_translucence_icon", 1, 5 }, { "Rezept: Elixier der Macht", "Tex_recipes_06_b", 2, 1 },
	{ "Eschenscheit", "ash_billet_icon", 1, 20 }, { "Leygewebte Robe", "leyweave_robe_icon", 2, 1 },
	{ "Westwacht-Hellebarde", "westwatch_halberd_icon", 2, 1 }, { "Sonnenblütenblüte", "Inv_Flower_1", 1, 18 },
	{ "Siegelring des Wegfarers", "wayfarers_signet_icon", 2, 1 },
}

function GetComparisonInventorySlot() return -1 end

local items = {}
local function Item(name, icon, quality, count, bagSlots)
	return setmetatable({
		GetId = function() return 1 end, GetName = function() return name end, GetQuality = function() return quality end,
		GetIcon = function() return "Interface/Icons/Items/" .. icon .. ".htex" end, GetStackCount = function() return count end,
		IsUsable = function() return true end, IsBound = function() return false end, GetBagSlots = function() return bagSlots or 0 end,
		IsSameItem = function() return false end, GetDescription = function() return "" end, GetInventoryType = function() return "NON_EQUIP" end,
		GetSpell = function() return nil end, GetSpellTriggerType = function() return nil end, GetProficiency = function() return nil end,
		GetStatType = function() return nil end, GetStatAttribute = function() return -1 end,
		-- Everything else the tooltip asks for is a number.
	}, { __index = function(_, method) if method:match("^Get") then return function() return 0 end end end })
end

local previousItem = GetInventorySlotItem
function GetInventorySlotItem(unit, slot)
	return items[slot] or (slot >= 65280 and slot <= 65298 and previousItem(unit, slot)) or nil
end

local function FillBags(count, slotId, sizes, contents, share, slots)
	for index = 0, count - 1 do
		local size = sizes[index] or 0
		if size > 0 then
			local id = slotId(index)
			items[id] = Item("Tasche", BAG_ICONS[size] or BAG_ICONS[8], 1, 1, size)
			for slot = 0, size - 1 do
				slots[#slots + 1] = (id % 256) * 256 + slot
			end
		end
	end
	-- The first part of the slots is full, some of the others hold something.
	for index, slot in ipairs(slots) do
		if index <= #slots * share or index % 7 == 3 then
			items[slot] = Item(table.unpack(contents[(index - 1) % #contents + 1]))
		end
	end
end

--- Shows the inventory. bagSlots and realmBagSlots: unlocked slots; bags and realmBags: sizes, 0-based;
--- fill: the share of the slots that are full; money: in copper.
function UiTest.ShowInventory(options)
	UiTest.data.numBagSlots, UiTest.data.numRealmBagSlots = options.bagSlots, options.realmBagSlots
	UiTest.data.bags, UiTest.data.realmBags = options.bags, options.realmBags or {}
	UiTest.data.money = options.money

	local slots = {}
	for index = 0, 15 do slots[#slots + 1] = GetBackpackSlot(index) end
	FillBags(options.bagSlots, GetBagSlotId, options.bags, OWN_ITEMS, options.fill or 0.7, slots)
	FillBags(options.realmBagSlots, GetRealmBagSlotId, options.realmBags or {}, REALM_ITEMS, options.realmFill or 0.7, {})

	UiTest.FireEvent("BAG_SLOTS_CHANGED")
	UiTest.FireEvent("EQUIPMENT_CHANGED")
	UiTest.FireEvent("MONEY_CHANGED")
	InventoryFrame:Show()
end

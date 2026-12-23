-- Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
--
-- Attribute stages of the shipped data (attributes.data, classes.data, spells.data) with the numbers
-- filled in. The class of a unit decides its spells of stage 2 and 3, unit.assignedPoints[attributeId]
-- its stage. Mirrored by hand: update the texts when tools/attributes/author_stages.py changes them.

UiTest.data.attributeStages = {
	thresholds = { 5, 10, 15 },
	-- attribute id -> spell of stage 1
	universal = { [5] = 2100, [6] = 2101, [7] = 2102, [8] = 2103, [9] = 2104 },
	-- class -> attribute id -> spells of stage 2 and 3
	classes = {
		Mage = { [5] = { 2110, 2111 }, [6] = { 2112, 2113 }, [7] = { 2114, 2115 }, [8] = { 2116, 2117 }, [9] = { 2118, 2119 } },
		Warrior = { [5] = { 2120, 2121 }, [6] = { 2122, 2123 }, [7] = { 2124, 2125 }, [8] = { 2126, 2127 }, [9] = { 2128, 2129 } },
		Cleric = { [5] = { 2130, 2131 }, [6] = { 2132, 2133 }, [7] = { 2134, 2135 }, [8] = { 2136, 2137 }, [9] = { 2138, 2139 } },
		Acolyte = { [5] = { 2140, 2141 }, [6] = { 2142, 2143 }, [7] = { 2144, 2145 }, [8] = { 2146, 2147 }, [9] = { 2148, 2149 } },
		Scout = { [5] = { 2150, 2151 }, [6] = { 2152, 2153 }, [7] = { 2154, 2155 }, [8] = { 2156, 2157 }, [9] = { 2158, 2159 } },
	},
}

-- Spell id -> name, description
local stageTexts = {
	enUS = {
		[2100] = { "Overwhelming Might", "Increases your damage and healing done by 3%." },
		[2101] = { "Deadly Precision", "Increases the damage and healing of your critical hits by 10 percentage points." },
		[2102] = { "Hardy Constitution", "Increases your maximum health by 5%." },
		[2103] = { "Inner Fire", "Increases your mana regeneration, rage generation and energy regeneration by 5%." },
		[2104] = { "Sixth Sense", "Reduces the damage you take by 3%." },
		[2110] = { "Residual Power", "After you kill an enemy, your next damaging spell within 10 seconds deals 12% more damage." },
		[2111] = { "Residual Power", "After you kill an enemy, your next damaging spell within 10 seconds deals 24% more damage." },
		[2112] = { "Spell Cadence", "After a critical hit with a spell, your next spell with a cast time within 10 seconds is cast 0.3 seconds faster." },
		[2113] = { "Spell Cadence", "After a critical hit with a spell, your next two spells with a cast time within 10 seconds are each cast 0.3 seconds faster." },
		[2114] = { "Rime Shell", "When Frost Nova hits an enemy, you take 10% less damage for 8 seconds." },
		[2115] = { "Rime Shell", "When Frost Nova hits an enemy, you take 20% less damage for 8 seconds." },
		[2116] = { "Aether Harvest", "After you kill an enemy, your mana regeneration is increased by 50% for 6 seconds, even while casting." },
		[2117] = { "Aether Harvest", "After you kill an enemy, your mana regeneration is increased by 50% for 12 seconds, even while casting." },
		[2118] = { "Flicker Step", "When you are hit in melee, you move 20% faster for 3 seconds. At most once every 15 seconds." },
		[2119] = { "Flicker Step", "When you are hit in melee, you move 40% faster for 3 seconds. At most once every 15 seconds." },
		[2120] = { "Carry Through", "After Charge, your next weapon technique within 8 seconds deals 20% more damage." },
		[2121] = { "Carry Through", "After Charge, your next weapon technique within 8 seconds deals 40% more damage." },
		[2122] = { "Taste of Battle", "Your critical weapon hits grant you 5 rage. At most once every 3 seconds." },
		[2123] = { "Taste of Battle", "Your critical weapon hits grant you 10 rage. At most once every 3 seconds." },
		[2124] = { "Rousing Cry", "Battlecry restores 8% of your maximum health. At most once every 60 seconds." },
		[2125] = { "Rousing Cry", "Battlecry restores 16% of your maximum health. At most once every 60 seconds." },
		[2126] = { "Spoils of Rage", "Killing an enemy grants you 8 rage." },
		[2127] = { "Spoils of Rage", "Killing an enemy grants you 16 rage." },
		[2128] = { "Set Stance", "After you dodge, parry or block an attack, your armor is increased by 10% for 6 seconds." },
		[2129] = { "Set Stance", "After you dodge, parry or block an attack, your armor is increased by 20% for 6 seconds." },
		[2130] = { "Righteous Echo", "After Smite or Holy Fire, your next healing spell within 10 seconds is 10% stronger." },
		[2131] = { "Righteous Echo", "After Smite or Holy Fire, your next healing spell within 10 seconds is 20% stronger." },
		[2132] = { "Flowing Grace", "Your critical hits with spells and heals restore 2% of your maximum mana. At most once every 3 seconds." },
		[2133] = { "Flowing Grace", "Your critical hits with spells and heals restore 4% of your maximum mana. At most once every 3 seconds." },
		[2134] = { "Gentle Ward", "The target of your Healing Light takes 3% less damage for 6 seconds." },
		[2135] = { "Gentle Ward", "The target of your Healing Light takes 6% less damage for 6 seconds." },
		[2136] = { "Answered Prayer", "Healing Light has a 5% chance to make your next spell within 10 seconds cost no mana." },
		[2137] = { "Answered Prayer", "Healing Light has a 10% chance to make your next spell within 10 seconds cost no mana." },
		[2138] = { "Hurried Prayer", "When you are hit in melee, your next Healing Light within 8 seconds is cast 0.5 seconds faster. At most once every 10 seconds." },
		[2139] = { "Hurried Prayer", "When you are hit in melee, your next Healing Light within 8 seconds is cast 1 second faster. At most once every 10 seconds." },
		[2140] = { "Gathering Dark", "Each damage tick of Corrupting Touch increases the damage of your next Shadowbolt by 2%, stacking up to 5 times. Lasts 10 seconds." },
		[2141] = { "Gathering Dark", "Each damage tick of Corrupting Touch increases the damage of your next Shadowbolt by 4%, stacking up to 5 times. Lasts 10 seconds." },
		[2142] = { "Festering Shadow", "Critical hits with Shadowbolt increase your periodic damage by 5% for 10 seconds." },
		[2143] = { "Festering Shadow", "Critical hits with Shadowbolt increase your periodic damage by 10% for 10 seconds." },
		[2144] = { "Feast of Souls", "Killing an enemy heals you for 5% of your maximum health." },
		[2145] = { "Feast of Souls", "Killing an enemy heals you for 10% of your maximum health." },
		[2146] = { "Essence Conduit", "Each time Drain Essence deals damage, you have a 45% chance to gain 1% of your maximum mana." },
		[2147] = { "Essence Conduit", "Each time Drain Essence deals damage, you have a 45% chance to gain 2% of your maximum mana." },
		[2148] = { "Enfeebling Shroud", "Enemies that hit you in melee deal 5% less damage for 6 seconds." },
		[2149] = { "Enfeebling Shroud", "Enemies that hit you in melee deal 10% less damage for 6 seconds." },
		[2150] = { "Opening Throw", "After Throwing Knife, your next melee technique within 6 seconds deals 15% more damage." },
		[2151] = { "Opening Throw", "After Throwing Knife, your next melee technique within 6 seconds deals 30% more damage." },
		[2152] = { "Quickening Cuts", "Your critical melee hits increase your attack speed by 4% for 6 seconds." },
		[2153] = { "Quickening Cuts", "Your critical melee hits increase your attack speed by 8% for 6 seconds." },
		[2154] = { "Catch Your Breath", "Evasive Step heals you for 5% of your maximum health." },
		[2155] = { "Catch Your Breath", "Evasive Step heals you for 10% of your maximum health." },
		[2156] = { "Fluid Motion", "Quick Cut has a 15% chance to refund 20 energy." },
		[2157] = { "Fluid Motion", "Quick Cut has a 30% chance to refund 20 energy." },
		[2158] = { "Slipstream", "After you dodge, you move 15% faster for 4 seconds." },
		[2159] = { "Slipstream", "After you dodge, you move 30% faster for 4 seconds." },
	},
	deDE = {
		[2100] = { "Überwältigende Macht", "Erhöht Euren Schaden und Eure Heilung um 3%." },
		[2101] = { "Tödliche Präzision", "Erhöht den Schaden und die Heilung Eurer kritischen Treffer um 10 Prozentpunkte." },
		[2102] = { "Robuste Natur", "Erhöht Eure maximale Gesundheit um 5%." },
		[2103] = { "Inneres Feuer", "Erhöht Eure Manaregeneration, Wuterzeugung und Energieregeneration um 5%." },
		[2104] = { "Sechster Sinn", "Verringert den Schaden, den Ihr erleidet, um 3%." },
		[2110] = { "Restenergie", "Nachdem Ihr einen Feind getötet habt, verursacht Euer nächster Schadenszauber innerhalb von 10 Sekunden 12% mehr Schaden." },
		[2111] = { "Restenergie", "Nachdem Ihr einen Feind getötet habt, verursacht Euer nächster Schadenszauber innerhalb von 10 Sekunden 24% mehr Schaden." },
		[2112] = { "Zauberkadenz", "Nach einem kritischen Treffer mit einem Zauber wird Euer nächster Zauber mit Zauberzeit innerhalb von 10 Sekunden um 0,3 Sekunden schneller gewirkt." },
		[2113] = { "Zauberkadenz", "Nach einem kritischen Treffer mit einem Zauber werden Eure nächsten beiden Zauber mit Zauberzeit innerhalb von 10 Sekunden jeweils 0,3 Sekunden schneller gewirkt." },
		[2114] = { "Reifhülle", "Wenn „Frostnova“ einen Feind trifft, erleidet Ihr 8 Sekunden lang 10% weniger Schaden." },
		[2115] = { "Reifhülle", "Wenn „Frostnova“ einen Feind trifft, erleidet Ihr 8 Sekunden lang 20% weniger Schaden." },
		[2116] = { "Ätherernte", "Nachdem Ihr einen Feind getötet habt, ist Eure Manaregeneration 6 Sekunden lang um 50% erhöht, auch während Ihr zaubert." },
		[2117] = { "Ätherernte", "Nachdem Ihr einen Feind getötet habt, ist Eure Manaregeneration 12 Sekunden lang um 50% erhöht, auch während Ihr zaubert." },
		[2118] = { "Flackerschritt", "Wenn Ihr im Nahkampf getroffen werdet, bewegt Ihr Euch 3 Sekunden lang 20% schneller. Höchstens einmal alle 15 Sekunden." },
		[2119] = { "Flackerschritt", "Wenn Ihr im Nahkampf getroffen werdet, bewegt Ihr Euch 3 Sekunden lang 40% schneller. Höchstens einmal alle 15 Sekunden." },
		[2120] = { "Durchschlag", "Nach „Sturmangriff“ verursacht Eure nächste Waffentechnik innerhalb von 8 Sekunden 20% mehr Schaden." },
		[2121] = { "Durchschlag", "Nach „Sturmangriff“ verursacht Eure nächste Waffentechnik innerhalb von 8 Sekunden 40% mehr Schaden." },
		[2122] = { "Kampfrausch", "Eure kritischen Waffentreffer gewähren Euch 5 Wut. Höchstens einmal alle 3 Sekunden." },
		[2123] = { "Kampfrausch", "Eure kritischen Waffentreffer gewähren Euch 10 Wut. Höchstens einmal alle 3 Sekunden." },
		[2124] = { "Belebender Ruf", "„Schlachtruf“ stellt 8% Eurer maximalen Gesundheit wieder her. Höchstens einmal alle 60 Sekunden." },
		[2125] = { "Belebender Ruf", "„Schlachtruf“ stellt 16% Eurer maximalen Gesundheit wieder her. Höchstens einmal alle 60 Sekunden." },
		[2126] = { "Zornesbeute", "Wenn Ihr einen Feind tötet, erhaltet Ihr 8 Wut." },
		[2127] = { "Zornesbeute", "Wenn Ihr einen Feind tötet, erhaltet Ihr 16 Wut." },
		[2128] = { "Fester Stand", "Nachdem Ihr einem Angriff ausgewichen seid oder ihn pariert oder geblockt habt, ist Eure Rüstung 6 Sekunden lang um 10% erhöht." },
		[2129] = { "Fester Stand", "Nachdem Ihr einem Angriff ausgewichen seid oder ihn pariert oder geblockt habt, ist Eure Rüstung 6 Sekunden lang um 20% erhöht." },
		[2130] = { "Rechtschaffenes Echo", "Nach „Zerschmettern“ oder „Heiliges Feuer“ ist Euer nächster Heilzauber innerhalb von 10 Sekunden um 10% stärker." },
		[2131] = { "Rechtschaffenes Echo", "Nach „Zerschmettern“ oder „Heiliges Feuer“ ist Euer nächster Heilzauber innerhalb von 10 Sekunden um 20% stärker." },
		[2132] = { "Strömende Gnade", "Eure kritischen Treffer mit Zaubern und Heilungen stellen 2% Eures maximalen Manas wieder her. Höchstens einmal alle 3 Sekunden." },
		[2133] = { "Strömende Gnade", "Eure kritischen Treffer mit Zaubern und Heilungen stellen 4% Eures maximalen Manas wieder her. Höchstens einmal alle 3 Sekunden." },
		[2134] = { "Sanfter Schutz", "Das Ziel von „Heilendes Licht“ erleidet 6 Sekunden lang 3% weniger Schaden." },
		[2135] = { "Sanfter Schutz", "Das Ziel von „Heilendes Licht“ erleidet 6 Sekunden lang 6% weniger Schaden." },
		[2136] = { "Erhörtes Gebet", "Mit einer Chance von 5% bewirkt „Heilendes Licht“, dass Euer nächster Zauber innerhalb von 10 Sekunden kein Mana kostet." },
		[2137] = { "Erhörtes Gebet", "Mit einer Chance von 10% bewirkt „Heilendes Licht“, dass Euer nächster Zauber innerhalb von 10 Sekunden kein Mana kostet." },
		[2138] = { "Hastiges Gebet", "Wenn Ihr im Nahkampf getroffen werdet, wird „Heilendes Licht“ innerhalb von 8 Sekunden einmal um 0,5 Sekunden schneller gewirkt. Höchstens einmal alle 10 Sekunden." },
		[2139] = { "Hastiges Gebet", "Wenn Ihr im Nahkampf getroffen werdet, wird „Heilendes Licht“ innerhalb von 8 Sekunden einmal um 1 Sekunde schneller gewirkt. Höchstens einmal alle 10 Sekunden." },
		[2140] = { "Aufziehende Dunkelheit", "Jedes Mal, wenn „Verderbliche Berührung“ Schaden verursacht, richtet Euer nächster „Schattenblitz“ 2% mehr Schaden an. Bis zu 5-mal stapelbar. Hält 10 Sekunden an." },
		[2141] = { "Aufziehende Dunkelheit", "Jedes Mal, wenn „Verderbliche Berührung“ Schaden verursacht, richtet Euer nächster „Schattenblitz“ 4% mehr Schaden an. Bis zu 5-mal stapelbar. Hält 10 Sekunden an." },
		[2142] = { "Schwärender Schatten", "Kritische Treffer mit „Schattenblitz“ erhöhen Euren regelmäßigen Schaden 10 Sekunden lang um 5%." },
		[2143] = { "Schwärender Schatten", "Kritische Treffer mit „Schattenblitz“ erhöhen Euren regelmäßigen Schaden 10 Sekunden lang um 10%." },
		[2144] = { "Seelenmahl", "Wenn Ihr einen Feind tötet, werdet Ihr um 5% Eurer maximalen Gesundheit geheilt." },
		[2145] = { "Seelenmahl", "Wenn Ihr einen Feind tötet, werdet Ihr um 10% Eurer maximalen Gesundheit geheilt." },
		[2146] = { "Essenzleiter", "Jedes Mal, wenn „Essenzentzug“ Schaden verursacht, besteht eine Chance von 45%, dass Ihr 1% Eures maximalen Manas erhaltet." },
		[2147] = { "Essenzleiter", "Jedes Mal, wenn „Essenzentzug“ Schaden verursacht, besteht eine Chance von 45%, dass Ihr 2% Eures maximalen Manas erhaltet." },
		[2148] = { "Entkräftender Schleier", "Feinde, die Euch im Nahkampf treffen, verursachen 6 Sekunden lang 5% weniger Schaden." },
		[2149] = { "Entkräftender Schleier", "Feinde, die Euch im Nahkampf treffen, verursachen 6 Sekunden lang 10% weniger Schaden." },
		[2150] = { "Auftaktwurf", "Nach „Wurfmesser“ verursacht Eure nächste Nahkampftechnik innerhalb von 6 Sekunden 15% mehr Schaden." },
		[2151] = { "Auftaktwurf", "Nach „Wurfmesser“ verursacht Eure nächste Nahkampftechnik innerhalb von 6 Sekunden 30% mehr Schaden." },
		[2152] = { "Beschleunigende Schnitte", "Eure kritischen Nahkampftreffer erhöhen Euer Angriffstempo 6 Sekunden lang um 4%." },
		[2153] = { "Beschleunigende Schnitte", "Eure kritischen Nahkampftreffer erhöhen Euer Angriffstempo 6 Sekunden lang um 8%." },
		[2154] = { "Durchatmen", "„Ausweichschritt“ heilt Euch um 5% Eurer maximalen Gesundheit." },
		[2155] = { "Durchatmen", "„Ausweichschritt“ heilt Euch um 10% Eurer maximalen Gesundheit." },
		[2156] = { "Fließende Bewegung", "„Schneller Schnitt“ hat eine Chance von 15%, Euch 20 Energie zurückzugeben." },
		[2157] = { "Fließende Bewegung", "„Schneller Schnitt“ hat eine Chance von 30%, Euch 20 Energie zurückzugeben." },
		[2158] = { "Windschatten", "Nachdem Ihr ausgewichen seid, bewegt Ihr Euch 4 Sekunden lang 15% schneller." },
		[2159] = { "Windschatten", "Nachdem Ihr ausgewichen seid, bewegt Ihr Euch 4 Sekunden lang 30% schneller." },
	},
}

local stageSpells = {}
for id, texts in pairs(stageTexts[UiTest.locale] or stageTexts.enUS) do
	stageSpells[id] = { id = id, name = texts[1], description = texts[2] }
end

gameData = gameData or {}
gameData.spells = gameData.spells or {
	GetById = function(self, id)
		return stageSpells[id]
	end
}

function GetSpellDescription(spell)
	return spell.description
end

function GetAttributeStageInfo(attributeId, stage)
	local data = UiTest.data.attributeStages
	local threshold = data.universal[attributeId] and data.thresholds[stage]
	if not threshold then
		return 0, 0
	end
	if stage == 1 then
		return threshold, data.universal[attributeId]
	end
	local classStages = data.classes[UiTest.data.units.player.class] or {}
	return threshold, (classStages[attributeId] or {})[stage - 1] or 0
end

--- Assigns a point the way the server answers a click on an add button.
function AddAttributePoint(attributeId)
	local player = UiTest.data.units.player
	if player.availableAttributePoints < 1 then
		return
	end
	player.availableAttributePoints = player.availableAttributePoints - 1
	player.assignedPoints[attributeId] = (player.assignedPoints[attributeId] or 0) + 1
	player.stats[attributeId] = (player.stats[attributeId] or 0) + 1
	UiTest.FireEvent("PLAYER_ATTRIBUTES_CHANGED")
end

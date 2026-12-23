# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Converts the game data to the five new attributes Might, Finesse, Fortitude, Fervor and Instinct
(see docs/superpowers/specs/2026-12-22-attribute-rework-design.md).

    py tools/attributes/rework_attributes.py            # show what would change
    py tools/attributes/rework_attributes.py --apply    # write editor data + ClientDB

Idempotent. The tables below are the source of the class factors, item_overrides.json that of the
hand-picked item attributes and attribute_texts.json that of the spell and item texts that name an
attribute: change them here and apply again instead of editing the data. The flat
class values are solved from the snapshot of the values before the rework (stat_model.py), so that a
character without points and gear is about as strong as before.

Deleting an override does not revert the item, because the old attributes are gone from the data.
Restore the unconverted items.data first, then apply:

    git -C data/editor checkout 090d764 -- data/items.data

This also drops every item edit made after that commit: note those edits before and repeat them afterwards.
"""

import argparse
import json
import sys
from pathlib import Path

from data_io import CLIENT_DB, EDITOR, load_modules, read
from stat_model import (ACOLYTE, ATTRIBUTE_STAT_START, BASE_VALUE, CLERIC, MAGE, MAX_ATTRIBUTES, OLD_ATTRIBUTES,
                        SCOUT, WARRIOR, class_values, creature_values, derive_from_base, load_baseline)

STAMINA, STRENGTH, AGILITY, INTELLECT, SPIRIT = OLD_ATTRIBUTES
MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = range(5, 10)

# Locale indices of base/localization.h
EN_US, DE_DE, EN_GB, FR_FR, RU_RU = range(5)
LOCALES = {"enUS": EN_US, "deDE": DE_DE, "enGB": EN_GB, "frFR": FR_FR, "ruRU": RU_RU}

ATTRIBUTES = [
    # id, name, description, level up text, {locale: (name, description, level up text)}
    (MIGHT, "Might", "Increases your attack power. Also strengthens the spells and healing of casters.", "You have gained %d might.", {
        DE_DE: ("Macht", "Erhöht Eure Angriffskraft. Stärkt bei Zauberkundigen auch Zauber und Heilung.",
                "Eure Macht wurde um %d Punkt(e) erhöht."),
        FR_FR: ("Puissance", "Augmente votre puissance d'attaque. Renforce aussi les sorts et les soins des lanceurs de sorts.",
                "Vous avez gagné %d point(s) de puissance."),
        RU_RU: ("Мощь", "Увеличивает силу атаки. У заклинателей также усиливает заклинания и исцеление.",
                "Ваша мощь увеличилась на %d."),
    }),
    (FINESSE, "Finesse",
     "Increases your chance to critically hit with attacks, spells and heals, and your critical damage.",
     "You have gained %d finesse.", {
        DE_DE: ("Finesse",
                "Erhöht Eure Chance auf kritische Treffer mit Angriffen, Zaubern und Heilungen sowie Euren kritischen Schaden.",
                "Eure Finesse wurde um %d Punkt(e) erhöht."),
        FR_FR: ("Finesse", "Augmente vos chances de coup critique avec les attaques, les sorts et les soins, ainsi que vos dégâts critiques.",
                "Vous avez gagné %d point(s) de finesse."),
        RU_RU: ("Искусность", "Повышает вероятность критического удара атак, заклинаний и исцеления, а также критический урон.",
                "Ваша искусность увеличилась на %d."),
    }),
    (FORTITUDE, "Fortitude", "Increases your health, your armor and your health regeneration while out of combat.",
     "You have gained %d fortitude.", {
        DE_DE: ("Zähigkeit",
                "Erhöht Eure Gesundheit, Eure Rüstung und Eure Gesundheitsregeneration außerhalb des Kampfes.",
                "Eure Zähigkeit wurde um %d Punkt(e) erhöht."),
        FR_FR: ("Ténacité", "Augmente vos points de vie, votre armure et votre régénération de vie hors combat.",
                "Vous avez gagné %d point(s) de ténacité."),
        RU_RU: ("Стойкость", "Увеличивает запас здоровья, броню и восстановление здоровья вне боя.",
                "Ваша стойкость увеличилась на %d."),
    }),
    (FERVOR, "Fervor", "Increases your mana and mana regeneration, your rage generation and your energy regeneration.",
     "You have gained %d fervor.", {
        DE_DE: ("Eifer", "Erhöht Euer Mana und Eure Manaregeneration, Eure Wuterzeugung und Eure Energieregeneration.",
                "Euer Eifer wurde um %d Punkt(e) erhöht."),
        FR_FR: ("Ferveur", "Augmente votre mana et sa régénération, votre génération de rage et votre régénération d'énergie.",
                "Vous avez gagné %d point(s) de ferveur."),
        RU_RU: ("Рвение", "Увеличивает запас маны и её восстановление, накопление ярости и восстановление энергии.",
                "Ваше рвение увеличилось на %d."),
    }),
    (INSTINCT, "Instinct", "Increases your chance to dodge and lowers the chance that you are critically hit.",
     "You have gained %d instinct.", {
        DE_DE: ("Instinkt", "Erhöht Eure Ausweichchance und verringert die Chance, dass Ihr kritisch getroffen werdet.",
                "Euer Instinkt wurde um %d Punkt(e) erhöht."),
        FR_FR: ("Instinct", "Augmente vos chances d'esquive et réduit les chances que vous subissiez un coup critique.",
                "Vous avez gagné %d point(s) d'instinct."),
        RU_RU: ("Чутьё", "Повышает вероятность уклонения и снижает вероятность получить критический удар.",
                "Ваше чутьё увеличилось на %d."),
    }),
]

# Might, Finesse, Fortitude, Fervor, Instinct at level 10. Every class starts at 20 in all of them.
GROWTH_LEVEL = 10
CLASS_GROWTH = {
    WARRIOR: (28, 24, 28, 22, 22),
    MAGE: (28, 26, 22, 28, 20),
    CLERIC: (26, 22, 24, 30, 22),
    ACOLYTE: (28, 22, 26, 28, 20),
    SCOUT: (26, 30, 23, 23, 22),
}

# {field: (attribute, factor)}: every point adds factor (fields in FACTORS_ABOVE_20: every point above 20)
COMMON_FACTORS = {"armorStatSources": (FORTITUDE, 2.0)}
CLASS_FACTORS = {
    WARRIOR: {"attackPowerStatSources": (MIGHT, 2.5), "healthStatSources": (FORTITUDE, 15.0),
              "blockvaluestatsources": (FORTITUDE, 0.5)},
    MAGE: {"attackPowerStatSources": (MIGHT, 1.0), "healthStatSources": (FORTITUDE, 8.0),
           "manaStatSources": (FERVOR, 18.0)},
    CLERIC: {"attackPowerStatSources": (MIGHT, 1.0), "healthStatSources": (FORTITUDE, 8.0),
             "manaStatSources": (FERVOR, 13.0)},
    ACOLYTE: {"attackPowerStatSources": (MIGHT, 1.0), "healthStatSources": (FORTITUDE, 10.0),
              "manaStatSources": (FERVOR, 13.0)},
    SCOUT: {"attackPowerStatSources": (MIGHT, 2.5), "healthStatSources": (FORTITUDE, 10.0)},
}
FACTOR_FIELDS = ("attackPowerStatSources", "armorStatSources", "healthStatSources", "manaStatSources",
                 "blockvaluestatsources")
FACTORS_ABOVE_20 = {"blockvaluestatsources"}

# {field: (attribute, points)}: that many points above 20 add 1. A class entry replaces the common one.
# Spell damage, healing, crit and attack power are balanced with balance_report.py.
# Only casters have spell damage and healing: no spell of the Warrior or the Scout has a power factor.
COMMON_RATIOS = {
    "meleeCritSources": (FINESSE, 1.5),
    "spellCritSources": (FINESSE, 1.5),
    "critDamageSources": (FINESSE, 1.0),
    "dodgeSources": (INSTINCT, 2.5),
    "critTakenSources": (INSTINCT, 3.0),
}
CLASS_RATIOS = {
    WARRIOR: {"healthRegenSources": (FORTITUDE, 1.75), "rageGenerationSources": (FERVOR, 1 / 1.5),
              "meleeCritSources": (FINESSE, 3.5), "spellCritSources": (FINESSE, 3.5)},
    MAGE: {"healthRegenSources": (FORTITUDE, 3.25), "manaRegenSources": (FERVOR, 6.0),
           "spellDamageSources": (MIGHT, 1 / 1.6), "healingSources": (MIGHT, 1 / 0.8),
           "meleeCritSources": (FINESSE, 1.0), "spellCritSources": (FINESSE, 1.0)},
    CLERIC: {"healthRegenSources": (FORTITUDE, 4.0), "manaRegenSources": (FERVOR, 5.5),
             "spellDamageSources": (MIGHT, 1 / 0.8), "healingSources": (MIGHT, 1.0)},
    ACOLYTE: {"healthRegenSources": (FORTITUDE, 5.5), "manaRegenSources": (FERVOR, 7.5),
              "spellDamageSources": (MIGHT, 1.0), "healingSources": (MIGHT, 1 / 0.8),
              "meleeCritSources": (FINESSE, 1.25), "spellCritSources": (FINESSE, 1.25)},
    SCOUT: {"healthRegenSources": (FORTITUDE, 1.5), "energyRegenSources": (FERVOR, 1 / 1.5),
            "meleeCritSources": (FINESSE, 2.0), "spellCritSources": (FINESSE, 2.0)},
}
RATIO_FIELDS = (*COMMON_RATIOS, "spellDamageSources", "healingSources", "healthRegenSources", "manaRegenSources",
                "rageGenerationSources", "energyRegenSources")

# Creatures: new attribute -> old attribute with the same value
CREATURE_ATTRIBUTES = {MIGHT: STRENGTH, FINESSE: AGILITY, FORTITUDE: STAMINA, FERVOR: INTELLECT, INSTINCT: AGILITY}
CREATURE_SOURCES = {
    "attackPowerStatSources": MIGHT,
    "armorStatSources": FINESSE,
    "healthStatSources": FORTITUDE,
    "manaStatSources": FERVOR,
    "manaRegenSources": FERVOR,
    "meleeCritSources": FINESSE,
    "dodgeSources": INSTINCT,
}

# Items: old attribute -> (new attribute that gets half, rounded up; new attribute that gets the rest)
ITEM_ATTRIBUTES = {STAMINA: (FORTITUDE, FORTITUDE), STRENGTH: (MIGHT, MIGHT), AGILITY: (MIGHT, FINESSE),
                   INTELLECT: (MIGHT, FERVOR), SPIRIT: (FERVOR, FERVOR)}
# Hand-picked attributes, {item id: {attribute name: value}}. They replace what the table above gives.
ITEM_OVERRIDES = Path(__file__).with_name("item_overrides.json")

# game/aura.h, game/spell.h
SCHOOL_DAMAGE = 2
HEALTH_LEECH = 9
MOD_STAT, MOD_STAT_PCT, MOD_POWER_REGEN_PERCENT = 11, 31, 39
POWER_MANA = 0
DMG_CLASS_MELEE = 2

# Spells: old attribute of a ModStat or ModStatPct effect -> new one. Agility has no single successor.
SPELL_ATTRIBUTES = {STAMINA: FORTITUDE, STRENGTH: MIGHT, INTELLECT: FERVOR, SPIRIT: FERVOR}
# Versatility raises all attributes, so its five old ones become the five new ones
VERSATILITY = 248
VERSATILITY_ATTRIBUTES = dict(zip(OLD_ATTRIBUTES, (MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT)))
# The buffs of Void Resurgence raise mana regeneration in percent instead of Spirit. The percentage counts for
# all mana regeneration, not only for the part from Spirit, so it is lower than before (33, 66 and 100).
VOID_RESURGENCE = {119: 18, 120: 36, 121: 55}
# Share of the spell damage that the direct damage of a spell gets. Until the rework spell damage counted a second
# time in full; these factors make up for most of it, only for characters that have spell damage. The spells of
# creatures (158, 275, 180) are copies and keep the ratio to the player's.
POWER_FACTORS = {
    4: 0.56, 1427: 0.56,                       # Fireball, before 0.333
    3: 0.48, 18: 0.61, 158: 0.48, 275: 0.32,   # Frostbolt, before 0.357, 0.45, 0.357, 0.24
    23: 0.57, 74: 0.57, 180: 0.57,             # Shadowbolt, before 0.357
    1332: 0.4,                                 # Drain Essence (one tick), before 0.15
}
# Rend, Deep Wound, Wounded, Open Vein: the melee damage class gives their ticks the melee crit chance
BLEEDS = (19, 148, 165, 1101)
# {file: {entry id: {field: {locale: text}}}}. They replace the texts in the data.
TEXTS = Path(__file__).with_name("attribute_texts.json")


def build_attributes(m):
    attributes = m["attributes"].Attributes()
    previous = {entry.id: entry for entry in read(m["attributes"], "Attributes", "attributes.data").entry}
    for attribute_id, name, description, level_up_text, localized in ATTRIBUTES:
        entry = attributes.entry.add(id=attribute_id, name=name, description=description, levelUpText=level_up_text)
        for locale, (loc_name, loc_description, loc_level_up) in sorted(localized.items()):
            entry.name_loc.add(locale=locale, value=loc_name)
            entry.description_loc.add(locale=locale, value=loc_description)
            entry.levelUpText_loc.add(locale=locale, value=loc_level_up)
        # The stages belong to author_stages.py
        if attribute_id in previous:
            entry.stageThresholds.extend(previous[attribute_id].stageThresholds)
            if previous[attribute_id].HasField("stageSpell"):
                entry.stageSpell = previous[attribute_id].stageSpell
    return attributes


def growth(class_id, level):
    """Base attributes of a class: linear from 20 at level 1 to the table at level 10."""
    steps = GROWTH_LEVEL - 1
    return [0] * len(OLD_ATTRIBUTES) + [round(BASE_VALUE + (target - BASE_VALUE) * (level - 1) / steps)
                                        for target in CLASS_GROWTH[class_id]]


def solve_flat(before, from_attributes):
    """The flat value for which flat + from_attributes misses both values before by the same share."""
    (y1, y2), (a1, a2) = before, from_attributes
    return round((2 - a1 / y1 - a2 / y2) / (1 / y1 + 1 / y2), 3)


def calibrate_class(entry, before):
    """Sets the flat values of a class so that its derived values match those before the rework."""
    health = CLASS_FACTORS[entry.id]["healthStatSources"]
    mana = CLASS_FACTORS[entry.id].get("manaStatSources")
    for level, base in enumerate(entry.levelbasevalues, start=1):
        base.health = before[level]["health"] - derive_from_base(base.attributes[health[0]], health[1])
        if mana:
            base.mana = before[level]["mana"] - derive_from_base(base.attributes[mana[0]], mana[1])

    entry.attackPowerPerLevel = entry.attackPowerOffset = 0.0
    entry.healthRegenPerTick = 0.0
    has_mana_regen = "manaRegenSources" in CLASS_RATIOS[entry.id]
    if has_mana_regen:
        entry.baseManaRegenPerTick = 0.0

    levels = (1, GROWTH_LEVEL)
    old = [before[level] for level in levels]
    new = [class_values(entry, level) for level in levels]
    missing = [o["attack_power"] - n["attack_power"] for o, n in zip(old, new)]
    entry.attackPowerPerLevel = round((missing[1] - missing[0]) / (levels[1] - levels[0]), 3)
    entry.attackPowerOffset = round(missing[0] - (missing[1] - missing[0]) / (levels[1] - levels[0]), 3)
    entry.healthRegenPerTick = solve_flat([o["health_regen"] for o in old], [n["health_regen"] for n in new])
    if has_mana_regen:
        entry.baseManaRegenPerTick = solve_flat([o["mana_regen"] for o in old], [n["mana_regen"] for n in new])


def rework_classes(m, baseline):
    classes = read(m["classes"], "Classes", "classes.data")
    for entry in classes.entry:
        if entry.id not in CLASS_GROWTH:
            raise SystemExit(f"class {entry.id} {entry.name}: no growth table - refusing to guess")
        for level, base in enumerate(entry.levelbasevalues, start=1):
            base.attributes[:] = growth(entry.id, level)

        factors = {**COMMON_FACTORS, **CLASS_FACTORS[entry.id]}
        for field in FACTOR_FIELDS:
            entry.ClearField(field)
            if field in factors:
                attribute, factor = factors[field]
                source = getattr(entry, field).add(statId=attribute, factor=factor)
                if field in FACTORS_ABOVE_20:
                    source.above = BASE_VALUE
        ratios = {**COMMON_RATIOS, **CLASS_RATIOS[entry.id]}
        for field in RATIO_FIELDS:
            entry.ClearField(field)
            if field in ratios:
                attribute, points_per = ratios[field]
                getattr(entry, field).add(attribute=attribute, pointsPer=points_per, above=BASE_VALUE)
        calibrate_class(entry, baseline["classes"][entry.id])
    return classes


def fit_mana_regen(entry, units):
    """Sets pointsPer and the flat mana regeneration of a unit class.

    Chooses the pair with the smallest largest relative deviation from the values before, over the
    creatures of the class at their levels. For a given pointsPer the best flat value follows from
    the extremes, so only pointsPer is searched."""
    entry.baseManaRegenPerTick = 0.0
    source = entry.manaRegenSources[0]
    source.pointsPer = 1.0
    samples = sorted({(creature_values(unit, entry, level)["mana_regen"], before["mana_regen"])
                      for unit, levels in units if unit.unitClassId == entry.id
                      for level, before in levels.items()})

    def best_flat(points_per):
        pairs = [(before, fervor / points_per) for fervor, before in samples]
        candidates = {max(0.0, solve_flat((y1, y2), (a1, a2))) for y1, a1 in pairs for y2, a2 in pairs}
        return min((max(abs(flat + a - y) / y for y, a in pairs), flat) for flat in candidates)

    (_, flat), points_per = min((best_flat(step / 10), step / 10) for step in range(5, 201))
    source.pointsPer = points_per
    entry.baseManaRegenPerTick = flat


def rework_unit_classes(m, baseline):
    unit_classes = read(m["unit_classes"], "UnitClasses", "unit_classes.data")
    for entry in unit_classes.entry:
        for base in entry.levelbasevalues:
            old = list(base.attributes)
            if len(old) == MAX_ATTRIBUTES:
                continue
            if len(old) != len(OLD_ATTRIBUTES):
                raise SystemExit(f"unit class {entry.id} {entry.name}: {len(old)} attributes - refusing to guess")
            base.attributes[:] = [0] * MAX_ATTRIBUTES
            for new, previous in CREATURE_ATTRIBUTES.items():
                base.attributes[new] = old[previous]

        for field, attribute in CREATURE_SOURCES.items():
            for source in getattr(entry, field):
                setattr(source, "statId" if field.endswith("StatSources") else "attribute", attribute)
        # Classes no creature uses keep their numbers
        if any(unit.unitClassId == entry.id for unit, _ in baseline["units"].values()):
            fit_mana_regen(entry, list(baseline["units"].values()))
    return unit_classes


def is_attribute(stat_type):
    return stat_type >= ATTRIBUTE_STAT_START


def with_attributes(stats, points):
    """The stats with their attributes replaced by points, {attribute id: value}, in the order of the ids."""
    return ([stat for stat in stats if not is_attribute(stat[0])]
            + [(ATTRIBUTE_STAT_START + attribute, value) for attribute, value in sorted(points.items()) if value])


def convert_item_stats(stats):
    """Converts the (stat type, value) pairs of an item. Items without an old attribute stay as they are."""
    old_types = {ATTRIBUTE_STAT_START + attribute for attribute in OLD_ATTRIBUTES}
    if not any(stat_type in old_types for stat_type, _ in stats):
        return list(stats)

    points = {}
    for stat_type, value in stats:
        if not is_attribute(stat_type):
            continue
        attribute = stat_type - ATTRIBUTE_STAT_START
        first, second = ITEM_ATTRIBUTES.get(attribute, (attribute, attribute))
        rest = value // 2
        points[first] = points.get(first, 0) + value - rest
        points[second] = points.get(second, 0) + rest
    return with_attributes(stats, points)


def override_item_stats(stats, override, label):
    """Replaces the attributes of an item by hand-picked ones with the same number of points."""
    ids = {name: attribute_id for attribute_id, name, *_ in ATTRIBUTES}
    points = {ids[name]: value for name, value in override.items()}
    before = sum(value for stat_type, value in stats if is_attribute(stat_type))
    if sum(points.values()) != before:
        raise SystemExit(f"{label}: has {before} attribute points, {ITEM_OVERRIDES.name} gives it {sum(points.values())}")
    return with_attributes(stats, points)


def set_text(entry, field, texts):
    """Writes a localized field. enUS is the plain field, enGB repeats it where the entry has one."""
    setattr(entry, field, texts["enUS"])
    localized = getattr(entry, field + "_loc")
    by_locale = {text.locale: text for text in localized}
    for locale, value in texts.items():
        if locale == "enUS":
            if EN_GB in by_locale:
                by_locale[EN_GB].value = value
        elif LOCALES[locale] in by_locale:
            by_locale[LOCALES[locale]].value = value
        else:
            localized.add(locale=LOCALES[locale], value=value)


def apply_texts(table, file_name):
    texts = json.loads(TEXTS.read_text(encoding="utf-8"))[file_name]
    entries = {entry.id: entry for entry in table.entry}
    for entry_id, fields in texts.items():
        if int(entry_id) not in entries:
            raise SystemExit(f"{TEXTS.name}: {file_name} has no entry {entry_id}")
        for field, by_locale in fields.items():
            set_text(entries[int(entry_id)], field, by_locale)


def convert_spell(entry):
    """Moves the attribute effects of a spell to the new attributes and sets the balanced values.

    Converted effects stay as they are."""
    attributes = VERSATILITY_ATTRIBUTES if entry.id == VERSATILITY else SPELL_ATTRIBUTES
    for effect in entry.effects:
        if effect.aura not in (MOD_STAT, MOD_STAT_PCT) or effect.miscvaluea not in OLD_ATTRIBUTES:
            continue
        if entry.id in VOID_RESURGENCE:
            effect.aura = MOD_POWER_REGEN_PERCENT
            effect.miscvaluea = POWER_MANA
        elif effect.miscvaluea in attributes:
            effect.miscvaluea = attributes[effect.miscvaluea]
        else:
            raise SystemExit(f"spell {entry.id} {entry.name}: attribute {effect.miscvaluea} - refusing to guess")

    for effect in entry.effects:
        if entry.id in VOID_RESURGENCE and effect.aura == MOD_POWER_REGEN_PERCENT:
            effect.basepoints = VOID_RESURGENCE[entry.id]
        elif entry.id in POWER_FACTORS and effect.type in (SCHOOL_DAMAGE, HEALTH_LEECH):
            effect.powerbonusfactor = POWER_FACTORS[entry.id]


def rework_spells(m):
    spells = read(m["spells"], "Spells", "spells.data")
    for entry in spells.entry:
        convert_spell(entry)
        if entry.id in BLEEDS:
            entry.dmgclass = DMG_CLASS_MELEE
    apply_texts(spells, "spells.data")
    return spells


def rework_items(m):
    items = read(m["items"], "Items", "items.data")
    overrides = {int(item_id): override
                 for item_id, override in json.loads(ITEM_OVERRIDES.read_text(encoding="utf-8")).items()}
    unknown = set(overrides) - {entry.id for entry in items.entry}
    if unknown:
        raise SystemExit(f"{ITEM_OVERRIDES.name}: no items with the ids {sorted(unknown)}")

    for entry in items.entry:
        old = [(stat.type, stat.value) for stat in entry.stats]
        new = convert_item_stats(old)
        if entry.id in overrides:
            new = override_item_stats(new, overrides[entry.id], f"item {entry.id} {entry.name}")
        if new != old:
            del entry.stats[:]
            for stat_type, value in new:
                entry.stats.add(type=stat_type, value=value)
    apply_texts(items, "items.data")
    return items


def describe(value):
    if hasattr(value, "ListFields"):
        return "{" + ", ".join(f"{field.name} {describe(item)}" for field, item in value.ListFields()) + "}"
    if isinstance(value, float):
        return f"{value:g}"
    if isinstance(value, (int, str)):
        return str(value)
    return "[" + ", ".join(describe(item) for item in value) + "]"


def changes(old, new, label):
    """One line per changed field of an entry."""
    lines = []
    for field in new.DESCRIPTOR.fields:
        before, after = getattr(old, field.name), getattr(new, field.name)
        if before == after:
            continue
        if field.name == "levelbasevalues":
            lines += [f"{label} level {level}: {describe(a)} -> {describe(b)}"
                      for level, (a, b) in enumerate(zip(before, after), start=1) if a != b]
        else:
            lines.append(f"{label} {field.name}: {describe(before)} -> {describe(after)}")
    return lines


def entry_changes(old, new, label):
    previous = {entry.id: entry for entry in old.entry}
    current = {entry.id for entry in new.entry}
    lines = [f"{label} {entry.id} {entry.name}: removed" for entry in old.entry if entry.id not in current]
    for entry in new.entry:
        if entry.id in previous:
            lines += changes(previous[entry.id], entry, f"{label} {entry.id} {entry.name}")
        else:
            lines.append(f"{label} {entry.id} {entry.name}: added {describe(entry)}")
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--apply", action="store_true", help="write the converted data")
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    m = load_modules()
    baseline = load_baseline()
    tables = [
        # file, container module and message, converted table, label, mirrored to the client
        ("attributes.data", "attributes", "Attributes", build_attributes(m), "attribute", True),
        ("classes.data", "classes", "Classes", rework_classes(m, baseline), "class", True),
        ("unit_classes.data", "unit_classes", "UnitClasses", rework_unit_classes(m, baseline), "unit class", False),
        ("items.data", "items", "Items", rework_items(m), "item", False),
        ("spells.data", "spells", "Spells", rework_spells(m), "spell", True),
    ]

    log = []
    outputs = []
    for file_name, module, container, converted, label, mirrored in tables:
        data = converted.SerializeToString()
        lines = entry_changes(read(m[module], container, file_name), converted, label)
        if lines:
            log += lines
            outputs.append((EDITOR / file_name, data))
        # ClientDB receives byte copies of the shared tables, exactly like mmo_edit's ExportToClient
        client = CLIENT_DB / file_name
        if mirrored and client.read_bytes() != data:
            log.append(f"{file_name}: update the client copy")
            outputs.append((client, data))

    print("\n".join(log) if log else "Nothing to change.")
    if args.apply:
        for path, data in outputs:
            path.write_bytes(data)
            print(f"wrote {path}")


if __name__ == "__main__":
    main()

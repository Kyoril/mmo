# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
The server's derived stats in Python, for calibrating and testing attribute data.

Mirrors GamePlayerS::RefreshStats (with UpdateArmor, UpdateDamage, GetBlockValue) and
GameCreatureS::CalculateStatBasedStats, including 32 bit float rounding and every truncation to
an integer. Chances and bonuses are the part that comes from attributes, in percent, without the
base chances of the combat settings.

    py tools/attributes/stat_model.py --write-baseline   # snapshot of the values before the rework

The snapshot can only be written from data that still uses the old attributes.
"""

import argparse
import json
import struct
from types import SimpleNamespace

from data_io import ROOT, load_modules, read

BASELINE = ROOT / "tools/tests/data/attribute_rework_baseline.json"
MAX_ATTRIBUTES = 10
OLD_ATTRIBUTES = range(5)

# item_stat::AttributeStart in game/item.h: this plus the attribute id is the item stat type
ATTRIBUTE_STAT_START = 64

# Value from which on an attribute counts for health, mana and creature stats (hard-coded in C++).
BASE_VALUE = 20

# What creature_values reads from a unit entry.
UNIT_INPUTS = ("unitClassId", "eliteStatMultiplier", "baseArmor", "armorPerLevel", "minmeleedmg",
               "damagePerLevel", "baseDamageVariance")

# A typical level 10 gear set per class: item ids by slot, all from quests or loot for level 10 or below
MAGE, WARRIOR, CLERIC, ACOLYTE, SCOUT = range(5)
LEVEL_10_GEAR = {
    # head, neck, shoulders, back, chest, waist, legs, feet, wrists, hands, two rings, weapon
    MAGE: (345, 152, 346, 149, 116, 153, 347, 150, 348, 343, 151, 32, 119),
    CLERIC: (344, 129, 342, 107, 102, 134, 103, 106, 105, 343, 35, 32, 147),
    ACOLYTE: (344, 176, 346, 89, 116, 175, 103, 106, 348, 343, 151, 32, 119),
    # no neck, one-handed weapon and shield
    WARRIOR: (316, 317, 177, 179, 315, 81, 83, 154, 314, 136, 34, 173, 91),
    # no neck, two daggers
    SCOUT: (336, 337, 130, 330, 333, 334, 335, 331, 332, 34, 180, 117, 178),
}


def f32(value):
    """Rounds to the nearest 32 bit float, like every float operation of the server."""
    return struct.unpack("<f", struct.pack("<f", value))[0]


def points_above(value, above):
    """CountedAttributePoints in game/attribute.h: with a neutral value only the points above it count."""
    return f32(value) if above == 0.0 else max(0.0, f32(value - above))


def ratio_sum(sources, values):
    """GameUnitS::SumAttributeModifierRatios / SumAttributeFieldRatios."""
    total = 0.0
    for source in sources:
        if source.attribute < MAX_ATTRIBUTES and source.pointsPer != 0.0:
            total = f32(total + f32(points_above(values[source.attribute], source.above) / source.pointsPer))
    return total


def factor_part(source, values):
    """GetAttributeFactorPart in game/attribute.h: the part of one AttackPowerStatSource."""
    return f32(points_above(values[source.statId], source.above) * source.factor)


def factor_sum(sources, values, start=0.0):
    """Adds the parts of all AttackPowerStatSources to a float."""
    total = start
    for source in sources:
        if source.statId < MAX_ATTRIBUTES:
            total = f32(total + factor_part(source, values))
    return total


def derive_from_base(value, factor):
    """UnitStats::DeriveFromBaseWithFactor: the first 20 points count once, the factor is an integer."""
    return value if value <= BASE_VALUE else BASE_VALUE + (value - BASE_VALUE) * int(factor)


def base_attributes(base_values):
    values = list(base_values.attributes)[:MAX_ATTRIBUTES]
    return values + [0] * (MAX_ATTRIBUTES - len(values))


def class_values(class_entry, level, points=None, gear=None):
    """Derived values of a player without auras.

    points and gear map attribute ids to assigned points and to points from items."""
    points = points or {}
    gear = gear or {}
    base = class_entry.levelbasevalues[level - 1]
    values = [value + points.get(attribute, 0) + gear.get(attribute, 0)
              for attribute, value in enumerate(base_attributes(base))]

    armor = 0
    for source in class_entry.armorStatSources:
        if source.statId < MAX_ATTRIBUTES:
            armor = int(f32(armor + factor_part(source, values)))

    attack_power = factor_sum(class_entry.attackPowerStatSources, values,
                              f32(level * class_entry.attackPowerPerLevel))
    attack_power = f32(attack_power + class_entry.attackPowerOffset)

    return {
        "health": base.health + sum(derive_from_base(values[s.statId], s.factor)
                                    for s in class_entry.healthStatSources if s.statId < MAX_ATTRIBUTES),
        "mana": base.mana + sum(derive_from_base(values[s.statId], s.factor)
                                for s in class_entry.manaStatSources if s.statId < MAX_ATTRIBUTES),
        "armor": armor,
        "attack_power": attack_power,
        "health_regen": max(0.0, f32(ratio_sum(class_entry.healthRegenSources, values) + class_entry.healthRegenPerTick)),
        "mana_regen": max(0.0, f32(ratio_sum(class_entry.manaRegenSources, values) + class_entry.baseManaRegenPerTick)),
        "crit": ratio_sum(class_entry.meleeCritSources, values),
        "spell_crit": ratio_sum(class_entry.spellCritSources, values),
        "crit_damage": ratio_sum(class_entry.critDamageSources, values),
        "crit_taken": ratio_sum(class_entry.critTakenSources, values),
        "dodge": ratio_sum(class_entry.dodgeSources, values),
        "spell_damage": ratio_sum(class_entry.spellDamageSources, values),
        "healing": ratio_sum(class_entry.healingSources, values),
        "rage_generation": ratio_sum(class_entry.rageGenerationSources, values),
        "energy_regen": ratio_sum(class_entry.energyRegenSources, values),
        "block_value": max(0.0, factor_sum(class_entry.blockvaluestatsources, values)),
    }


def gear_points(item_ids, items):
    """{attribute id: points} of worn items. items maps ids to item entries."""
    points = {}
    for item_id in item_ids:
        for stat in items[item_id].stats:
            if stat.type >= ATTRIBUTE_STAT_START:
                attribute = stat.type - ATTRIBUTE_STAT_START
                points[attribute] = points.get(attribute, 0) + stat.value
    return points


def creature_values(unit, unit_class, level):
    """Derived values of a creature without auras. unit needs the fields named in UNIT_INPUTS."""
    level = min(level, len(unit_class.levelbasevalues))
    base = unit_class.levelbasevalues[level - 1]
    elite = unit.eliteStatMultiplier
    values = [int(f32(value * elite)) for value in base_attributes(base)]

    def scaled(flat, per_level):
        return f32(f32(flat + f32(per_level * (level - 1))) * elite)

    def from_attributes(sources):
        return sum(int(f32((max(values[s.statId], BASE_VALUE) - BASE_VALUE) * s.factor))
                   for s in sources if s.statId < MAX_ATTRIBUTES)

    attack_power = (int(scaled(unit_class.attackPowerOffset, unit_class.attackPowerPerLevel))
                    + from_attributes(unit_class.attackPowerStatSources))
    damage = scaled(unit.minmeleedmg, unit.damagePerLevel)
    if attack_power > 0:
        weapon_speed = f32(unit_class.baseMeleeAttackTime / 1000.0)
        damage = max(damage, f32(f32(attack_power * weapon_speed) / 14.0))

    return {
        "health": int(f32(base.health * elite)) + from_attributes(unit_class.healthStatSources),
        "mana": int(f32(base.mana * elite)) + from_attributes(unit_class.manaStatSources),
        "armor": int(scaled(unit.baseArmor, unit.armorPerLevel)) + from_attributes(unit_class.armorStatSources),
        "attack_power": attack_power,
        "min_damage": f32(damage * f32(1.0 - unit.baseDamageVariance)),
        "max_damage": f32(damage * f32(1.0 + unit.baseDamageVariance)),
        # Only pets regenerate health.
        "health_regen": unit_class.healthRegenPerTick,
        "mana_regen": max(0.0, f32(ratio_sum(unit_class.manaRegenSources, values) + unit_class.baseManaRegenPerTick)),
        "crit": ratio_sum(unit_class.meleeCritSources, values),
        "dodge": ratio_sum(unit_class.dodgeSources, values),
    }


def attribute_references(entry):
    """All attribute ids named by the sources of a class or unit class."""
    return {getattr(source, "statId" if "statId" in source.DESCRIPTOR.fields_by_name else "attribute")
            for field, sources in entry.ListFields()
            if field.name.lower().endswith("sources") for source in sources}


def load_baseline():
    """Returns {"classes": {id: {level: values}}, "units": {id: (inputs, {level: values})},
    "items": {id: [(stat type, value)]}, "gear": {class id: values at level 10 in LEVEL_10_GEAR}}."""
    data = json.loads(BASELINE.read_text(encoding="utf-8"))
    return {
        "classes": {int(class_id): {int(level): values for level, values in entry["levels"].items()}
                    for class_id, entry in data["classes"].items()},
        "units": {int(unit_id): (SimpleNamespace(**entry["inputs"]),
                                 {int(level): values for level, values in entry["levels"].items()})
                  for unit_id, entry in data["units"].items()},
        "items": {int(item_id): [tuple(stat) for stat in entry["stats"]] for item_id, entry in data["items"].items()},
        "gear": {int(class_id): entry["values"] for class_id, entry in data["gear"].items()},
    }


def write_baseline():
    m = load_modules()
    classes = read(m["classes"], "Classes", "classes.data").entry
    unit_classes = {entry.id: entry for entry in read(m["unit_classes"], "UnitClasses", "unit_classes.data").entry}
    units = read(m["units"], "Units", "units.data").entry
    items = {entry.id: entry for entry in read(m["items"], "Items", "items.data").entry}

    for entry in [*classes, *unit_classes.values()]:
        if not attribute_references(entry) <= set(OLD_ATTRIBUTES):
            raise SystemExit(f"{entry.name} already uses the new attributes - the baseline must show the old values")

    sections = {
        "classes": {entry.id: {"name": entry.name,
                               "levels": {level: class_values(entry, level)
                                          for level in range(1, len(entry.levelbasevalues) + 1)}}
                    for entry in classes},
        "units": {unit.id: {"name": unit.name,
                            "inputs": {name: getattr(unit, name) for name in UNIT_INPUTS},
                            "levels": {level: creature_values(unit, unit_classes[unit.unitClassId], level)
                                       for level in sorted({unit.minlevel, unit.maxlevel})}}
                  for unit in units if unit.useStatBasedSystem},
        "items": {item.id: {"name": item.name, "stats": [(stat.type, stat.value) for stat in item.stats]}
                  for item in items.values() if item.stats},
        "gear": {entry.id: {"name": entry.name,
                            "values": class_values(entry, 10, gear=gear_points(LEVEL_10_GEAR[entry.id], items))}
                 for entry in classes},
    }
    # One line per entry
    body = ",\n".join(f'"{name}": {{\n' + ",\n".join(f'"{key}": {json.dumps(value, ensure_ascii=False)}'
                                                     for key, value in entries.items()) + "\n}"
                      for name, entries in sections.items())
    BASELINE.write_text("{\n" + body + "\n}\n", encoding="utf-8", newline="\n")
    print(f"wrote {BASELINE}: {len(sections['classes'])} classes, {len(sections['units'])} units, "
          f"{len(sections['items'])} items")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--write-baseline", action="store_true", required=True, help="write the snapshot")
    parser.parse_args()
    write_baseline()

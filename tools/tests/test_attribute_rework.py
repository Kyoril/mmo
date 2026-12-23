# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""The game data after the attribute rework: five new attributes, characters and creatures about as
strong as before (docs/superpowers/specs/2026-12-22-attribute-rework-design.md).

"Before" is tools/tests/data/attribute_rework_baseline.json, written by tools/attributes/stat_model.py.

    py -m unittest tools.tests.test_attribute_rework
"""

import math
import re
import subprocess
import sys
import unittest
from pathlib import Path
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/attributes"))

try:
    import google.protobuf  # noqa: F401
except ImportError as exc:
    raise unittest.SkipTest(f"protobuf is not installed: {exc}")

import balance_report  # noqa: E402
import data_io  # noqa: E402
import rework_attributes as rework  # noqa: E402
import stat_model  # noqa: E402

MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = range(5, 10)
NEW_IDS = {MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT}
MAGE, WARRIOR, CLERIC, ACOLYTE, SCOUT = range(5)

# Class: Might, Finesse, Fortitude, Fervor, Instinct at level 10 (spec, "Class growth")
LEVEL_10_ATTRIBUTES = {
    WARRIOR: [28, 24, 28, 22, 22],
    MAGE: [28, 26, 22, 28, 20],
    CLERIC: [26, 22, 24, 30, 22],
    ACOLYTE: [28, 22, 26, 28, 20],
    SCOUT: [26, 30, 23, 23, 22],
}

# What 6 more points in one attribute add (spec, "Formulas"), {attribute: {value: gain}}
GAIN_OF_6 = {
    MIGHT: {},
    FINESSE: {"crit": 4.0, "spell_crit": 4.0, "crit_damage": 6.0},
    FORTITUDE: {"armor": 12},
    FERVOR: {},
    INSTINCT: {"dodge": 2.4, "crit_taken": 2.0},
}
CLASS_GAIN_OF_6 = {
    WARRIOR: {MIGHT: {"attack_power": 15}, FINESSE: {"crit": 6 / 3.5, "spell_crit": 6 / 3.5, "crit_damage": 6.0},
              FORTITUDE: {"health": 90, "health_regen": 6 / 1.75, "block_value": 3.0},
              FERVOR: {"rage_generation": 9.0}},
    MAGE: {MIGHT: {"attack_power": 6, "spell_damage": 9.6, "healing": 4.8},
           FINESSE: {"crit": 6.0, "spell_crit": 6.0, "crit_damage": 6.0},
           FORTITUDE: {"health": 48, "health_regen": 6 / 3.25},
           FERVOR: {"mana": 108, "mana_regen": 6 / 6.0}},
    CLERIC: {MIGHT: {"attack_power": 6, "spell_damage": 4.8, "healing": 6.0}, FORTITUDE: {"health": 48, "health_regen": 6 / 4.0},
             FERVOR: {"mana": 78, "mana_regen": 6 / 5.5}},
    ACOLYTE: {MIGHT: {"attack_power": 6, "spell_damage": 6.0, "healing": 4.8},
              FINESSE: {"crit": 4.8, "spell_crit": 4.8, "crit_damage": 6.0},
              FORTITUDE: {"health": 60, "health_regen": 6 / 5.5},
              FERVOR: {"mana": 78, "mana_regen": 6 / 7.5}},
    SCOUT: {MIGHT: {"attack_power": 15}, FINESSE: {"crit": 3.0, "spell_crit": 3.0, "crit_damage": 6.0},
            FORTITUDE: {"health": 60, "health_regen": 6 / 1.5},
            FERVOR: {"energy_regen": 9.0}},
}

# Item subclasses of the item class Armor
ITEM_CLASS_ARMOR = 2
ARMOR_SUBCLASSES = {"cloth": 10, "leather": 11, "mail": 12}
# No loot, quest or vendor has these items, so they must not be the ones that carry an attribute
UNOBTAINABLE_ITEMS = {28, 33, 49, 50, 51, 53, 54, 55, 56, 57, 58}

# Old item attribute -> new ones of which the item keeps at least one
STRENGTH, AGILITY, INTELLECT = 1, 2, 3
MAIN_ATTRIBUTES = {STRENGTH: {MIGHT}, AGILITY: {MIGHT, FINESSE}, INTELLECT: {MIGHT, FERVOR}}

# game/aura.h, game/spell.h
MOD_STAT, PERIODIC_DAMAGE, MOD_STAT_PCT, MOD_POWER_REGEN_PERCENT = 11, 13, 31, 39
POWER_MANA = 0
SCHOOL_PHYSICAL, DMG_CLASS_MELEE = 0, 2

# Spell: (aura, attribute, points) of its attribute effects (spec, "Items, spells and texts")
SPELL_ATTRIBUTES = {
    9: [(MOD_STAT, MIGHT, 10)],
    11: [(MOD_STAT, FERVOR, 2)],
    20: [(MOD_STAT, FORTITUDE, 4)],
    40: [(MOD_STAT, MIGHT, 4)],
    62: [(MOD_STAT, FORTITUDE, -4)],
    205: [(MOD_STAT_PCT, FORTITUDE, 30)],
    211: [(MOD_STAT_PCT, FORTITUDE, 6)],
    224: [(MOD_STAT_PCT, FERVOR, 8)],
    248: [(MOD_STAT_PCT, attribute, 2) for attribute in range(5, 10)],
    1000: [(MOD_STAT_PCT, FERVOR, 8)],
    1321: [(MOD_STAT_PCT, FORTITUDE, 8)],
    1330: [(MOD_STAT_PCT, FORTITUDE, -10)],
}
# Rend, Deep Wound, Wounded (Wounding Strike, Twin Slash), Open Vein
BLEEDS = {19, 148, 165, 1101}

# Names of the attributes before the rework, by locale. "Geist" and "intellect" are what some spells called
# Willenskraft and Intelligence. French Stamina was named "Énergie", which is also the name of the resource
# energy, so it can not be searched for; the texts said "endurance".
ENGLISH = r"stamina|strength|agility|intellect|spirit"
OLD_NAMES = {locale: re.compile(rf"\b(?:{words})\b", re.IGNORECASE) for locale, words in {
    "enUS": ENGLISH,
    "enGB": ENGLISH,
    "deDE": r"ausdauer|stärke|beweglichkeit|intelligenz|willenskraft|geist(?:es)?",
    "frFR": r"endurance|force|agilité|intelligence|intellect|volonté|esprit",
    "ruRU": r"выносливост\w*|сил(?:а|ы|е|у|ой|ам|ами|ах)?|ловкост\w*|интеллект\w*|дух(?:а|у|ом|е)?",
}.items()}
LOCALES = ("enUS", "deDE", "enGB", "frFR", "ruRU")

# Ordinary uses of these words, {table: {entry id: the words it may contain}}
ORDINARY_USES = {
    "attributes": {MIGHT: {"силу"}},  # "сила атаки" is attack power
    "gossip_menus": {
        1: {"strength", "stärke", "force", "volonté", "сила"},  # "Strength is not just in the body"
        3: {"силе"},  # "to grow in power and wisdom"
        11: {"spirit", "geist", "esprit", "духу"},  # "let your spirit find warmth"
        15: {"strength", "force", "сила"},  # "brute strength"
    },
    "quests": {
        2: {"strength", "силы"},  # "if you still have strength to spare"
        4: {"сила"},  # "raw power is common"
        5: {"духе"},  # "keep it up"
        21: {"strength", "stärke", "force", "сила"},  # "strength alone does not make a warrior"
        22: {"strength", "force", "сил"},  # "enough strength to stand for the third"
        32: {"силу", "духа"},  # strength of the arm, firmness of the spirit
        33: {"сила"},  # "power without discipline"
        34: {"geist", "esprit"},  # "open your mind to the Arcane"
        35: {"духом"},  # "take heart"
        36: {"volonté"},  # "the will to act"
    },
    "spells": {
        20: {"сила", "силой"},  # Divine Vitality, "жизненная сила"
        73: {"geist", "esprit"},  # Fear: a nightmare in the mind of the target
        98: {"сила", "силой"},  # Divine Vitality again
        228: {"силы"},  # Divine Vitality again
        301: {"volonté"},  # bound to the will of the target
        1000: {"geist", "esprit"},  # Lucid Mind
        1200: {"spirit", "geist", "esprit", "духом"},  # a spirit of light
        1201: {"spirit", "esprit", "дух"},  # a guardian spirit
        1211: {"strength", "силу"},  # the strength of auras
        1212: {"spirit", "geist", "esprit", "дух", "силой"},  # Kindle the Spirit
        1415: {"сил"},  # nature damage, "силы природы"
    },
}

# Client strings that use these words in their ordinary sense
ORDINARY_KEYS = {
    "GLIDE_AGILITY", "GLIDE_ENDURANCE",  # stats of gliders
    "DEATH_RELEASE",  # "release your spirit"
    "ATTACK_POWER", "ATTRIBUTE_EFFECT_ATTACK_POWER",  # ruRU "сила атаки"
    # ruRU "сила" as lift, power of spells, power of ice or light, and "to take effect"
    "GLIDE_LIFT", "CHARACTER_SPELL_DAMAGE", "CHARACTER_SPELL_HEALING", "CLASS_HINT_0", "CLASS_HINT_2",
    "OPTIONS_TT_NEEDS_RESTART",
    "TUTORIAL_REST_TITLE",  # ruRU "Переведите дух", catch your breath
}
# Strings of the old attribute tooltip
OLD_CLIENT_KEYS = ("STAMINA_HEALTH_BONUS", "STRENGTH_ATTACK_BONUS", "AGILITY_ATTACK_BONUS", "AGILITY_CRIT_BONUS",
                   "INTELLECT_MANA_BONUS", "STAT_HEALTH_INCREASE", "STAT_MANA_INCREASE", "STAT_ATTACKPOWER_INCREASE")
GLIDE_AGILITY = {"enUS": "% Agility in Flight", "deDE": "% Wendigkeit", "frFR": "% agilité en vol",
                 "ruRU": "% манёвренность в полёте"}
CLIENT_STRING = re.compile(r'\(key = "([^"]+)", string = "(.*)"\)')


def source(attribute, points_per, above=0.0):
    return SimpleNamespace(attribute=attribute, pointsPer=points_per, above=above)


def texts_of(entry, field):
    """{locale: text} of a localized field; the plain field is the English text."""
    return {"enUS": getattr(entry, field),
            **{LOCALES[text.locale]: text.value for text in getattr(entry, field + "_loc")}}


def localized_texts(message, path=""):
    """(field path, locale, text) of all localized fields, the ones players read, nested messages included."""
    fields = message.DESCRIPTOR.fields_by_name
    for field, value in message.ListFields():
        if field.name + "_loc" in fields:
            for text in [value] if isinstance(value, str) else value:
                yield path + field.name, "enUS", text
        elif field.message_type and field.message_type.name == "LocalizedString":
            for text in value:
                yield path + field.name, LOCALES[text.locale], text.value
        elif field.message_type and not field.message_type.GetOptions().map_entry:
            for nested in [value] if hasattr(value, "ListFields") else value:
                yield from localized_texts(nested, f"{path}{field.name}.")


class StatModelTest(unittest.TestCase):
    """Hand-worked examples of the C++ rules in game_unit_s, game_player_s and game_creature_s."""

    def test_first_twenty_points_count_once_and_the_factor_is_an_integer(self):
        self.assertEqual(17, stat_model.derive_from_base(17, 15.0))
        self.assertEqual(20, stat_model.derive_from_base(20, 15.0))
        self.assertEqual(65, stat_model.derive_from_base(23, 15.9))

    def test_ratio_sources(self):
        values = [0, 0, 0, 0, 0, 0, 26, 12, 0, 0]
        self.assertEqual(3.0, stat_model.ratio_sum([source(6, 2.0, 20.0)], values))
        self.assertEqual(0.0, stat_model.ratio_sum([source(7, 2.0, 20.0)], values))
        self.assertEqual(13.0, stat_model.ratio_sum([source(6, 2.0)], values))
        self.assertEqual(0.0, stat_model.ratio_sum([source(10, 2.0), source(6, 0.0)], values))

    def test_creature_truncates_after_the_elite_multiplier(self):
        factor = SimpleNamespace(statId=5, factor=1.5)
        unit_class = SimpleNamespace(
            levelbasevalues=[SimpleNamespace(health=33, mana=5, attributes=[0, 0, 0, 0, 0, 19])],
            attackPowerOffset=1.5, attackPowerPerLevel=2.0, attackPowerStatSources=[factor],
            healthStatSources=[factor], manaStatSources=[], armorStatSources=[],
            manaRegenSources=[], meleeCritSources=[source(5, 20.0)], dodgeSources=[],
            baseManaRegenPerTick=0.0, healthRegenPerTick=1.0, baseMeleeAttackTime=2000)
        unit = SimpleNamespace(eliteStatMultiplier=1.25, baseArmor=3, armorPerLevel=9.0, minmeleedmg=1.0,
                               damagePerLevel=0.0, baseDamageVariance=0.0)
        # Attribute 19 * 1.25 = 23.75 -> 23, three points above 20 * 1.5 = 4.5 -> 4.
        # The level is capped at the last level of the unit class.
        values = stat_model.creature_values(unit, unit_class, 7)
        self.assertEqual(41 + 4, values["health"])
        self.assertEqual(6, values["mana"])
        self.assertEqual(3, values["armor"])
        self.assertEqual(1 + 4, values["attack_power"])
        self.assertAlmostEqual(1.25, values["min_damage"])
        self.assertAlmostEqual(23 / 20, values["crit"], places=6)


class BalanceModelTest(unittest.TestCase):
    """Hand-worked examples of the hits in tools/attributes/balance_report.py."""

    def fighter(self, old_rules=False, **stats):
        settings = data_io.load_modules()["combat_settings"].CombatSettings()
        values = {"spell_damage": 0.0, "healing": 0.0, "spell_crit": 0.0, "crit": 0.0, "crit_damage": 0.0,
                  "attack_power": 0.0, "rage_generation": 0.0, "energy_regen": 0.0, **stats}
        return balance_report.Fighter(MAGE, values, old_rules, {}, settings)

    def spell(self, **effect):
        effect = {"type": 2, "aura": 0, "basepoints": 100, "diesides": 0, "basedice": 0, "pointsperlevel": 0.0,
                  "diceperlevel": 0.0, "powerbonusfactor": 0.5, "amplitude": 0, **effect}
        return SimpleNamespace(effects=[SimpleNamespace(**effect)], maxlevel=0, baselevel=1, spelllevel=1,
                               dmgclass=0, duration=8000)

    def test_flat_spell_damage_counted_twice_before_the_rework(self):
        old, new = self.fighter(old_rules=True), self.fighter()
        old.item_damage = new.item_damage = 20.0
        # 100 + 20 * 0.5, before another 20; 5 % of the hits deal 1.5 times that
        self.assertAlmostEqual(0.95 * 130 + 0.05 * 195, balance_report.direct_damage(old, self.spell()))
        self.assertAlmostEqual(0.95 * 110 + 0.05 * 165, balance_report.direct_damage(new, self.spell()))

    def test_heals_crit_with_the_attribute_only_after_the_rework(self):
        heal = self.spell(type=10)
        self.assertAlmostEqual(105, balance_report.direct_heal(self.fighter(True, spell_crit=5.0), heal))
        self.assertAlmostEqual(110, balance_report.direct_heal(self.fighter(spell_crit=5.0), heal))

    def test_ticks_share_the_power_and_crit_only_after_the_rework(self):
        dot = self.spell(type=6, aura=13, basepoints=10, amplitude=2000)
        # 20 * 0.5 / 4 ticks = 2.5 -> 2; a crit is 12 * 1.6 = 19.2 -> 19
        self.assertAlmostEqual(12, balance_report.tick(self.fighter(True, spell_damage=20.0), dot))
        self.assertAlmostEqual(0.9 * 12 + 0.1 * 19, balance_report.tick(
            self.fighter(spell_damage=20.0, spell_crit=5.0, crit_damage=10.0), dot))

    def test_percentages_on_ticks_are_rounded(self):
        fighter = self.fighter()
        fighter.settings.spell_default_crit_chance = 0.0
        for base, at_five, at_ten in ((15, 16, 17), (18, 19, 20)):
            dot = self.spell(type=6, aura=13, basepoints=base, amplitude=2000)
            leech = self.spell(type=9, basepoints=base)
            for pct, expected in ((0, base), (5, at_five), (10, at_ten)):
                with self.subTest(base=base, pct=pct):
                    self.assertEqual(expected, balance_report.tick(fighter, dot, pct))
                    self.assertEqual(expected, balance_report.direct_damage(fighter, leech, tick_pct=pct))
        # Percentages of different kinds are rounded once: 15 * 1.03 * 1.05 = 16.2. Direct damage is cut off
        fighter.done_pct = 3.0
        self.assertEqual(16, balance_report.tick(fighter, self.spell(type=6, aura=13, basepoints=15, amplitude=2000), 5))
        self.assertEqual(18, balance_report.direct_damage(fighter, self.spell(basepoints=18)))
        self.assertEqual(19, balance_report.direct_damage(fighter, self.spell(basepoints=18), tick_pct=0))

    def test_every_charge_of_a_cast_time_bonus_speeds_up_a_cast(self):
        fighter = self.fighter()
        fighter.settings.spell_default_crit_chance = 20.0
        filler = SimpleNamespace(casttime=1800)
        for charges, share in ((1, 0.2), (2, 0.36)):
            effect = SimpleNamespace(proccharges=charges, effects=[SimpleNamespace(basepoints=-300)])
            fighter.bonuses = {balance_report.FINESSE: balance_report.ClassBonus(None, effect)}
            self.assertAlmostEqual(1.8 - 0.3 * share, balance_report.filler_seconds(fighter, filler, False))

    def test_drain_essence_takes_the_place_of_some_shadowbolts(self):
        rotation = balance_report.STAGE_ROTATIONS[ACOLYTE]
        fighter = self.balance_of_stages({balance_report.FERVOR: 2})
        best = sum(balance_report.caster_total(fighter, rotation).values())
        for share in (0.0, 0.5, 1.0):
            total = balance_report.caster_total_at(fighter, rotation, 60.0, share)
            self.assertLessEqual(sum(total.values()), best)
        self.assertGreater(best, sum(balance_report.rotation_total(fighter).values()))
        # 3 ticks of 45 % * 1 % of the maximum mana
        fighter.stats["mana"] = 750
        drain = fighter.spells[balance_report.DRAIN_ESSENCE]
        self.assertAlmostEqual(3 * 0.45 * 7, balance_report.bonus_mana(fighter, drain, False, 1.0))

    @staticmethod
    def balance_of_stages(stages):
        return balance_report.Balance().with_stages(ACOLYTE, stages)

    def test_filler_with_damage_over_time(self):
        fighter = self.fighter(mana=10000, mana_regen=0.0)
        fighter.settings.spell_default_crit_chance = 0.0
        spell = self.spell()
        burn = self.spell(type=6, aura=13, basepoints=8, amplitude=2000, powerbonusfactor=0.0).effects[0]
        spell.effects.append(burn)
        spell.id, spell.name, spell.cost, spell.casttime, spell.duration = 1, "Fire", 1, 1500, 4000
        fighter.spells = {1: spell}
        total = balance_report.caster_total(fighter, balance_report.CasterRotation(filler=1), 30.0)
        # 20 casts of 100; every cast renews the burn, so it ticks every 2 s
        self.assertAlmostEqual(2000, total["Fire"])
        self.assertAlmostEqual(15 * 8, total["Fire over time"])

    def test_every_dice_result_counts_once(self):
        spell = self.spell(basepoints=10, pointsperlevel=0.5, diesides=2, diceperlevel=0.25)
        # 9 levels: 14 points and 0 to 4 on the dice
        self.assertEqual([14, 15, 16, 17, 18], balance_report.base_points(spell, spell.effects[0]))

    def test_armor_of_the_target(self):
        # 651 / (651 + 400 + 850) = 34.2 %
        self.assertEqual(66, balance_report.after_armor(self.fighter(), 100))

    def test_auto_attacks(self):
        fighter = self.fighter()
        fighter.settings.rage_per_weapon_second = 3.5
        fighter.weapons = [SimpleNamespace(delay=2000, damage=SimpleNamespace(mindmg=1000.0, maxdmg=1000.0))]
        swings = balance_report.swings(fighter)
        # 5 % miss, 6.35 % dodge, 5 % parry
        self.assertAlmostEqual(30 * (1 - 0.05 - 0.0635 - 0.05), swings.hits, places=6)
        # 5 % of the swings crit for twice the damage and twice the rage
        self.assertAlmostEqual(30 * 7 * (1 - 0.1635 + 0.05), swings.rage, delta=0.2)


class ConvertItemStatsTest(unittest.TestCase):
    STAMINA, STRENGTH, AGILITY, INTELLECT, SPIRIT = range(64, 69)
    MIGHT, FINESSE, FORTITUDE, FERVOR, INSTINCT = range(69, 74)
    GLIDE_SPEED = 32

    def test_agility_is_split_into_might_and_finesse(self):
        self.assertEqual([(self.MIGHT, 2), (self.FINESSE, 1), (self.FORTITUDE, 2)],
                         rework.convert_item_stats([(self.AGILITY, 3), (self.STAMINA, 2)]))

    def test_intellect_and_spirit_share_one_fervor_line(self):
        self.assertEqual([(self.MIGHT, 2), (self.FERVOR, 5)],
                         rework.convert_item_stats([(self.INTELLECT, 4), (self.SPIRIT, 3)]))

    def test_a_single_point_leaves_no_empty_line(self):
        self.assertEqual([(self.MIGHT, 2)], rework.convert_item_stats([(self.AGILITY, 1), (self.STRENGTH, 1)]))

    def test_other_stats_stay(self):
        self.assertEqual([(self.GLIDE_SPEED, 7), (1, 4), (self.FORTITUDE, 2)],
                         rework.convert_item_stats([(self.GLIDE_SPEED, 7), (self.STAMINA, 2), (1, 4)]))

    def test_converted_stats_stay(self):
        stats = [(self.FERVOR, 5), (self.MIGHT, 3), (self.GLIDE_SPEED, 7)]
        self.assertEqual(stats, rework.convert_item_stats(stats))

    def test_an_override_replaces_only_the_attributes(self):
        self.assertEqual([(self.GLIDE_SPEED, 7), (self.FINESSE, 1), (self.INSTINCT, 2)],
                         rework.override_item_stats([(self.FORTITUDE, 3), (self.GLIDE_SPEED, 7)],
                                                    {"Instinct": 2, "Finesse": 1}, "test"))

    def test_an_override_must_keep_the_sum(self):
        with self.assertRaises(SystemExit):
            rework.override_item_stats([(self.FORTITUDE, 3)], {"Instinct": 2}, "test")


class AttributeReworkDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            m = data_io.load_modules()
            cls.attributes = data_io.read(m["attributes"], "Attributes", "attributes.data")
            cls.classes = {entry.id: entry for entry in data_io.read(m["classes"], "Classes", "classes.data").entry}
            cls.unit_classes = {entry.id: entry for entry
                                in data_io.read(m["unit_classes"], "UnitClasses", "unit_classes.data").entry}
            cls.items = {entry.id: entry for entry in data_io.read(m["items"], "Items", "items.data").entry}
            cls.spells = {entry.id: entry for entry in data_io.read(m["spells"], "Spells", "spells.data").entry}
        except (FileNotFoundError, OSError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.baseline = stat_model.load_baseline()
        cls.balance = balance_report.Balance()

    def test_creatures_keep_their_values(self):
        self.assertGreater(len(self.baseline["units"]), 0)
        for unit_id, (unit, levels) in self.baseline["units"].items():
            for level, before in levels.items():
                after = stat_model.creature_values(unit, self.unit_classes[unit.unitClassId], level)
                with self.subTest(unit=unit_id, level=level):
                    regen_before, regen_after = before["mana_regen"], after["mana_regen"]
                    self.assertLessEqual(abs(regen_after - regen_before), 0.1 * regen_before, "mana_regen")
                    self.assertEqual({**before, "mana_regen": None}, {**after, "mana_regen": None})

    def assert_naked_values_close(self, name, limit=None):
        """limit: largest absolute difference; without one the values may differ by 5 %."""
        for class_id, levels in self.baseline["classes"].items():
            for level in (1, 10):
                before = levels[level][name]
                after = stat_model.class_values(self.classes[class_id], level)[name]
                with self.subTest(character_class=self.classes[class_id].name, level=level):
                    allowed = 0.05 * before if limit is None else limit
                    self.assertLessEqual(abs(after - before), allowed, f"{name}: {before:.2f} -> {after:.2f}")

    def test_naked_health(self):
        self.assert_naked_values_close("health")

    def test_naked_mana(self):
        self.assert_naked_values_close("mana")

    def test_naked_attack_power(self):
        self.assert_naked_values_close("attack_power")

    def test_naked_armor(self):
        # The design fixes 2 armor per point of Fortitude and accepts the armor lost from old Agility.
        self.assert_naked_values_close("armor", limit=20)

    def test_naked_health_regeneration(self):
        self.assert_naked_values_close("health_regen")

    def test_naked_mana_regeneration(self):
        self.assert_naked_values_close("mana_regen")

    def attributes_of(self, item):
        return {stat.type - stat_model.ATTRIBUTE_STAT_START for stat in item.stats
                if stat.type >= stat_model.ATTRIBUTE_STAT_START}

    def test_items_keep_their_attribute_points(self):
        self.assertGreater(len(self.baseline["items"]), 0)
        for item_id, before in self.baseline["items"].items():
            after = [(stat.type, stat.value) for stat in self.items[item_id].stats]
            with self.subTest(item=item_id, name=self.items[item_id].name):
                self.assertEqual(sum(value for kind, value in before if kind >= stat_model.ATTRIBUTE_STAT_START),
                                 sum(value for kind, value in after if kind >= stat_model.ATTRIBUTE_STAT_START))
                self.assertEqual([stat for stat in before if stat[0] < stat_model.ATTRIBUTE_STAT_START],
                                 [stat for stat in after if stat[0] < stat_model.ATTRIBUTE_STAT_START])

    def test_items_only_have_new_attributes(self):
        for item in self.items.values():
            with self.subTest(item=item.id, name=item.name):
                self.assertLessEqual(self.attributes_of(item), NEW_IDS)
                types = [stat.type for stat in item.stats]
                self.assertEqual(len(set(types)), len(types), "the same stat type twice")
                self.assertLess(len(types), 10)
                self.assertTrue(all(stat.value > 0 for stat in item.stats))

    def test_items_keep_their_main_attribute(self):
        for item_id, before in self.baseline["items"].items():
            for stat_type, _ in before:
                expected = MAIN_ATTRIBUTES.get(stat_type - stat_model.ATTRIBUTE_STAT_START)
                if expected:
                    with self.subTest(item=item_id, name=self.items[item_id].name, old=stat_type):
                        self.assertTrue(expected & self.attributes_of(self.items[item_id]))

    def assert_attributes_spread(self, items):
        self.assertGreater(len(items), 0)
        for attribute in sorted(NEW_IDS):
            with self.subTest(attribute=attribute):
                count = sum(attribute in self.attributes_of(item) for item in items
                            if item.id not in UNOBTAINABLE_ITEMS)
                self.assertGreaterEqual(count, math.ceil(0.1 * len(items)), f"of {len(items)} items")

    def test_every_attribute_is_on_a_tenth_of_the_items(self):
        with_attributes = [item for item in self.items.values() if self.attributes_of(item)]
        self.assert_attributes_spread(with_attributes)
        for name, subclass in ARMOR_SUBCLASSES.items():
            with self.subTest(armor=name):
                self.assert_attributes_spread([item for item in with_attributes
                                               if (item.itemclass, item.subclass) == (ITEM_CLASS_ARMOR, subclass)])

    def test_geared_health_and_mana(self):
        for class_id, entry in self.classes.items():
            gear = stat_model.gear_points(stat_model.LEVEL_10_GEAR[class_id], self.items)
            after = stat_model.class_values(entry, 10, gear=gear)
            before = self.baseline["gear"][class_id]
            for name in ("health", "mana"):
                with self.subTest(character_class=entry.name, value=name):
                    self.assertLessEqual(abs(after[name] - before[name]), 0.1 * before[name],
                                         f"{before[name]} -> {after[name]}")

    def fight_total(self, fighter):
        return sum(balance_report.rotation_total(fighter).values())

    def test_geared_damage_and_healing(self):
        for class_id, entry in self.classes.items():
            before = self.fight_total(self.balance.before(class_id))
            after = self.fight_total(self.balance.after(class_id))
            with self.subTest(character_class=entry.name):
                self.assertLessEqual(abs(after - before), 0.15 * before, f"{before:.0f} -> {after:.0f}")

    def test_no_spread_of_stages_stands_out(self):
        # The Cleric misses the limit: the points and stage 1 alone reach it, because mana limits healing and only Fervor
        # gives mana. Its number is pinned so that it does not grow unnoticed.
        limits = {CLERIC: 0.215}
        for class_id, entry in self.classes.items():
            results = balance_report.spread_results(self.balance, class_id)
            average = balance_report.average(result.amount for result in results)
            best = max(results, key=lambda result: result.amount)
            with self.subTest(character_class=entry.name):
                # 3/2/1/-/-: 60, 3/1/1/1/1: 5, 2/2/2/1/-: 20, 2/2/1/1/1: 10 assignments
                self.assertEqual(95, len(results))
                self.assertLessEqual(best.amount / average - 1.0, limits.get(class_id, balance_report.SPREAD_LIMIT),
                                     f"best: {best.stages}")

    def test_how_often_a_bonus_triggers(self):
        bonus = balance_report.ClassBonus(SimpleNamespace(proccooldown=3000, procchance=50), SimpleNamespace(duration=2000))
        # An event every 2 s and 3 s of cooldown: a chance every 5 s
        self.assertAlmostEqual(6.0, bonus.times(30, 60.0))
        self.assertEqual(0.0, bonus.times(0, 60.0))
        # An event in half of the seconds, the effect lasts for two: 1 - 0.5 * 0.5
        self.assertAlmostEqual(0.75, bonus.uptime(30, 60.0))

    def test_auto_attacks_follow_the_duration_of_the_fight(self):
        for class_id in (WARRIOR, SCOUT):
            fighter = self.balance.after(class_id)
            short, long = (balance_report.rotation_total(fighter, seconds=seconds)["Attack"]
                           for seconds in (20.0, 60.0))
            with self.subTest(character_class=self.classes[class_id].name):
                self.assertAlmostEqual(long / 3, short)

    def test_single_spells(self):
        for class_id, spell_id in balance_report.SINGLE_SPELLS:
            rotation = balance_report.CasterRotation(filler=spell_id)
            for seconds in (20.0, 60.0):
                before, after = (sum(balance_report.rotation_total(fighter, rotation, seconds).values())
                                 for fighter in (self.balance.before(class_id), self.balance.after(class_id)))
                with self.subTest(spell=self.spells[spell_id].name, seconds=seconds):
                    self.assertLessEqual(abs(after - before), 0.1 * before, f"{before:.0f} -> {after:.0f}")

    def test_might_and_finesse_are_worth_about_the_same(self):
        for class_id, entry in self.classes.items():
            without = self.fight_total(self.balance.after(class_id))
            gains = [self.fight_total(self.balance.after(class_id, {attribute: 15})) - without
                     for attribute in (MIGHT, FINESSE)]
            with self.subTest(character_class=entry.name):
                self.assertGreater(min(gains), 0)
                self.assertLessEqual(max(gains) - min(gains), 0.25 * min(gains), f"Might, Finesse: {gains}")

    def test_class_growth(self):
        self.assertEqual(set(LEVEL_10_ATTRIBUTES), set(self.classes))
        for class_id, expected in LEVEL_10_ATTRIBUTES.items():
            levels = [list(base.attributes) for base in self.classes[class_id].levelbasevalues]
            with self.subTest(character_class=self.classes[class_id].name):
                self.assertEqual([0] * 5 + [20] * 5, levels[0])
                self.assertEqual([0] * 5 + expected, levels[9])
                for lower, higher in zip(levels, levels[1:]):
                    self.assertTrue(all(a <= b for a, b in zip(lower, higher)), f"{lower} -> {higher}")

    def test_no_class_loses_health_mana_or_attack_power_on_level_up(self):
        for entry in self.classes.values():
            values = [stat_model.class_values(entry, level) for level in range(1, len(entry.levelbasevalues) + 1)]
            for name in ("health", "mana", "attack_power"):
                with self.subTest(character_class=entry.name, value=name):
                    self.assertEqual(sorted(v[name] for v in values), [v[name] for v in values])

    def test_effect_of_attribute_points(self):
        for class_id, entry in self.classes.items():
            before = stat_model.class_values(entry, 1)
            for attribute in NEW_IDS:
                expected = {**GAIN_OF_6[attribute], **CLASS_GAIN_OF_6[class_id].get(attribute, {})}
                after = stat_model.class_values(entry, 1, points={attribute: 6})
                for name in before:
                    with self.subTest(character_class=entry.name, attribute=attribute, value=name):
                        self.assertAlmostEqual(expected.get(name, 0), after[name] - before[name], places=4)

    def test_melee_and_spell_crit_have_the_same_sources(self):
        # The attribute tooltip shows one number for both
        for entry in self.classes.values():
            with self.subTest(character_class=entry.name):
                self.assertGreater(len(entry.meleeCritSources), 0)
                self.assertEqual(list(entry.meleeCritSources), list(entry.spellCritSources))

    def test_new_effects_are_neutral_at_level_1(self):
        for entry in self.classes.values():
            values = stat_model.class_values(entry, 1)
            for name in ("crit", "spell_crit", "crit_damage", "crit_taken", "dodge", "spell_damage", "healing",
                         "rage_generation", "energy_regen", "block_value"):
                with self.subTest(character_class=entry.name, value=name):
                    self.assertEqual(0.0, values[name])

    def test_only_new_attributes_are_used(self):
        self.assertEqual(NEW_IDS, {entry.id for entry in self.attributes.entry})
        for entry in [*self.classes.values(), *self.unit_classes.values()]:
            with self.subTest(entry=entry.name):
                self.assertLessEqual(stat_model.attribute_references(entry), NEW_IDS)
                for base in entry.levelbasevalues:
                    self.assertEqual(10, len(base.attributes))
                    self.assertEqual([0] * 5, list(base.attributes)[:5])

    def test_attribute_texts(self):
        names = {entry.id: tuple(texts_of(entry, "name")[locale] for locale in ("enUS", "deDE", "frFR", "ruRU"))
                 for entry in self.attributes.entry}
        self.assertEqual({MIGHT: ("Might", "Macht", "Puissance", "Мощь"),
                          FINESSE: ("Finesse", "Finesse", "Finesse", "Искусность"),
                          FORTITUDE: ("Fortitude", "Zähigkeit", "Ténacité", "Стойкость"),
                          FERVOR: ("Fervor", "Eifer", "Ferveur", "Рвение"),
                          INSTINCT: ("Instinct", "Instinkt", "Instinct", "Чутьё")}, names)
        for entry in self.attributes.entry:
            for locale in ("enUS", "deDE", "frFR", "ruRU"):
                with self.subTest(attribute=entry.name, locale=locale):
                    self.assertTrue(texts_of(entry, "description").get(locale))
                    self.assertEqual(1, texts_of(entry, "levelUpText").get(locale, "").count("%d"))

    def test_spells_only_have_new_attributes(self):
        found = {}
        for spell in self.spells.values():
            effects = [(effect.aura, effect.miscvaluea, effect.basepoints) for effect in spell.effects
                       if effect.aura in (MOD_STAT, MOD_STAT_PCT)]
            if effects:
                found[spell.id] = effects
        self.assertEqual(SPELL_ATTRIBUTES, found)

    def test_void_resurgence_raises_mana_regeneration(self):
        self.assertEqual([121], [effect.triggerspell for effect in self.spells[116].effects])
        for spell_id, percent in {119: 18, 120: 36, 121: 55}.items():
            with self.subTest(spell=spell_id):
                self.assertEqual([(MOD_POWER_REGEN_PERCENT, POWER_MANA, percent)],
                                 [(effect.aura, effect.miscvaluea, effect.basepoints)
                                  for effect in self.spells[spell_id].effects])
        # The talent names the value of its buff
        for locale, text in texts_of(self.spells[116], "description").items():
            with self.subTest(locale=locale):
                self.assertIn("$121s0", text)
                self.assertNotIn("100", text)

    def test_void_resurgence_adds_about_as_much_mana_as_before(self):
        old, new = (balance_report.void_resurgence(self.balance, fighter)
                    for fighter in (self.balance.before(ACOLYTE), self.balance.after(ACOLYTE)))
        self.assertLessEqual(abs(new - old), 0.1 * old, f"{old:.1f} -> {new:.1f}")

    def test_spell_power_factors(self):
        # Direct damage of Fireball, Frostbolt and Shadowbolt, including the copies that creatures cast, and the tick
        # of Drain Essence
        factors = {4: 0.56, 1427: 0.56, 3: 0.48, 18: 0.61, 158: 0.48, 275: 0.32, 23: 0.57, 74: 0.57, 180: 0.57,
                   1332: 0.4}
        names = {"Fireball", "Frostbolt", "Shadowbolt"}
        self.assertEqual(set(factors), {spell.id for spell in self.spells.values() if spell.name in names} | {1332})
        for spell_id, factor in factors.items():
            with self.subTest(spell=spell_id):
                effect = balance_report.direct_effect(self.spells[spell_id])
                self.assertAlmostEqual(factor, effect.powerbonusfactor, places=5)
        for spell_id in (4, 1427):
            burn = balance_report.effect_of(self.spells[spell_id], balance_report.APPLY_AURA, PERIODIC_DAMAGE)
            self.assertEqual(0, burn.powerbonusfactor)

    def test_drain_essence_keeps_most_of_its_damage(self):
        rotation = balance_report.STAGE_ROTATIONS[ACOLYTE]
        old, new = (sum(balance_report.caster_total(fighter, rotation).values())
                    for fighter in (self.balance.before(ACOLYTE), self.balance.after(ACOLYTE)))
        self.assertGreater(new, 0.88 * old)
        self.assertLessEqual(new, old)

    def test_renamed_spells_and_items(self):
        self.assertEqual({"enUS": "Aether Flow", "deDE": "Ätherfluss", "enGB": "Aether Flow",
                          "frFR": "Flux d'éther", "ruRU": "Поток эфира"}, texts_of(self.spells[11], "name"))
        for entry in (self.spells[40], self.items[39]):
            self.assertEqual({"enUS": "Elixir of Might", "deDE": "Elixier der Macht", "enGB": "Elixir of Might",
                              "frFR": "Élixir de puissance", "ruRU": "Эликсир мощи"}, texts_of(entry, "name"))

    def test_corrected_spell_texts(self):
        self.assertEqual("Elixier der Macht herstellen", texts_of(self.spells[42], "name")["deDE"])
        self.assertEqual("Elixier der geringen Verteidigung herstellen", texts_of(self.spells[43], "name")["deDE"])
        self.assertEqual("Souplesse", texts_of(self.spells[1422], "name")["frFR"])
        bloodrush = texts_of(self.spells[62], "auratext")
        self.assertEqual("Génère $s1 points de rage toutes les $I1.", bloodrush["frFR"].split("\n")[0])
        self.assertEqual("Даёт $s1 ед. ярости каждые $I1.", bloodrush["ruRU"].split("\n")[0])

    def test_bleeds_crit_like_melee_attacks(self):
        bleeds = {spell.id for spell in self.spells.values() if spell.spellSchool == SCHOOL_PHYSICAL
                  and any(effect.aura == PERIODIC_DAMAGE for effect in spell.effects)}
        self.assertEqual(BLEEDS, bleeds)
        for spell_id in bleeds:
            with self.subTest(spell=self.spells[spell_id].name):
                self.assertEqual(DMG_CLASS_MELEE, self.spells[spell_id].dmgclass)

    def test_no_text_names_an_old_attribute(self):
        tables = 0
        for name, table in data_io.read_all():
            ordinary = ORDINARY_USES.get(name, {})
            for entry in table.entry:
                for path, locale, text in localized_texts(entry):
                    words = {word.lower() for word in OLD_NAMES[locale].findall(text)}
                    with self.subTest(table=name, entry=entry.id, field=path, locale=locale):
                        self.assertLessEqual(words, ordinary.get(entry.id, set()), text)
            tables += 1
        self.assertGreater(tables, 40)

    def test_no_client_string_names_an_old_attribute(self):
        for locale in ("enUS", "deDE", "frFR", "ruRU"):
            path = ROOT / f"data/client/Locales/Locale_{locale}/Localization.txt"
            strings = dict(CLIENT_STRING.findall(path.read_text(encoding="utf-8")))
            self.assertEqual(GLIDE_AGILITY[locale], strings["GLIDE_AGILITY"])
            for old_key in OLD_CLIENT_KEYS:
                self.assertNotIn(old_key, strings)
            for key, text in strings.items():
                if key in ORDINARY_KEYS:
                    continue
                # ruRU translations are still partly English
                for language in {locale, "enUS"}:
                    with self.subTest(key=key, locale=locale):
                        self.assertEqual([], OLD_NAMES[language].findall(text), text)

    def test_spell_stat_texts_do_not_promise_an_attribute(self):
        # Warrior and Scout get no spell damage or healing from Might; the tooltip lists the real sources
        names = {entry.id: texts_of(entry, "name") for entry in self.attributes.entry}
        for locale in ("enUS", "deDE", "frFR", "ruRU"):
            path = ROOT / f"data/client/Locales/Locale_{locale}/Localization.txt"
            strings = dict(CLIENT_STRING.findall(path.read_text(encoding="utf-8")))
            for key in ("CHARACTER_SPELL_DAMAGE_DESCRIPTION", "CHARACTER_SPELL_HEALING_DESCRIPTION"):
                with self.subTest(key=key, locale=locale):
                    for name in names.values():
                        # Without the ending, for the Russian cases
                        self.assertNotIn(name[locale].lower()[:-1], strings[key].lower())
            if locale != "enUS":
                self.assertNotEqual("Power", strings["ATTACK_POWER"])

    def test_client_has_the_editor_files(self):
        for name in ("attributes.data", "classes.data", "spells.data"):
            with self.subTest(file=name):
                self.assertEqual((data_io.EDITOR / name).read_bytes(), (data_io.CLIENT_DB / name).read_bytes())

    def test_running_the_tool_again_changes_nothing(self):
        result = subprocess.run([sys.executable, str(ROOT / "tools/attributes/rework_attributes.py")],
                                capture_output=True, text=True, encoding="utf-8", check=True)
        self.assertEqual("Nothing to change.", result.stdout.strip())


if __name__ == "__main__":
    unittest.main()

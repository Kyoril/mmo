# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""The game data after the attribute rework: five new attributes, characters and creatures about as
strong as before (docs/superpowers/specs/2026-12-22-attribute-rework-design.md).

"Before" is tools/tests/data/attribute_rework_baseline.json, written by tools/attributes/stat_model.py.

    py -m unittest tools.tests.test_attribute_rework
"""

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
    MIGHT: {"spell_damage": 4.8, "healing": 4.8},
    FINESSE: {"crit": 4.0, "spell_crit": 4.0, "crit_damage": 6.0},
    FORTITUDE: {"armor": 12},
    FERVOR: {},
    INSTINCT: {"dodge": 2.4, "crit_taken": 2.0},
}
CLASS_GAIN_OF_6 = {
    WARRIOR: {MIGHT: {"attack_power": 12}, FORTITUDE: {"health": 90, "health_regen": 6 / 1.75, "block_value": 3.0},
              FERVOR: {"rage_generation": 9.0}},
    MAGE: {MIGHT: {"attack_power": 6}, FORTITUDE: {"health": 48, "health_regen": 6 / 3.25},
           FERVOR: {"mana": 90, "mana_regen": 6 / 6.0}},
    CLERIC: {MIGHT: {"attack_power": 6}, FORTITUDE: {"health": 48, "health_regen": 6 / 4.0},
             FERVOR: {"mana": 78, "mana_regen": 6 / 5.5}},
    ACOLYTE: {MIGHT: {"attack_power": 6}, FORTITUDE: {"health": 60, "health_regen": 6 / 5.5},
              FERVOR: {"mana": 66, "mana_regen": 6 / 7.5}},
    SCOUT: {MIGHT: {"attack_power": 12}, FORTITUDE: {"health": 60, "health_regen": 6 / 1.5},
            FERVOR: {"energy_regen": 9.0}},
}


def source(attribute, points_per, above=0.0):
    return SimpleNamespace(attribute=attribute, pointsPer=points_per, above=above)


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


class AttributeReworkDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            m = data_io.load_modules()
            cls.attributes = data_io.read(m["attributes"], "Attributes", "attributes.data")
            cls.classes = {entry.id: entry for entry in data_io.read(m["classes"], "Classes", "classes.data").entry}
            cls.unit_classes = {entry.id: entry for entry
                                in data_io.read(m["unit_classes"], "UnitClasses", "unit_classes.data").entry}
        except (FileNotFoundError, OSError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.baseline = stat_model.load_baseline()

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
        names = {entry.id: (entry.name, {text.locale: text.value for text in entry.name_loc}.get(rework.DE_DE))
                 for entry in self.attributes.entry}
        self.assertEqual({MIGHT: ("Might", "Macht"), FINESSE: ("Finesse", "Finesse"),
                          FORTITUDE: ("Fortitude", "Zähigkeit"), FERVOR: ("Fervor", "Eifer"),
                          INSTINCT: ("Instinct", "Instinkt")}, names)
        for entry in self.attributes.entry:
            with self.subTest(attribute=entry.name):
                self.assertTrue(entry.description)
                self.assertEqual(1, entry.levelUpText.count("%d"))
                self.assertIn(rework.DE_DE, {text.locale for text in entry.description_loc})
                german = [text.value for text in entry.levelUpText_loc if text.locale == rework.DE_DE]
                self.assertEqual([1], [text.count("%d") for text in german])

    def test_client_has_the_editor_files(self):
        for name in ("attributes.data", "classes.data"):
            with self.subTest(file=name):
                self.assertEqual((data_io.EDITOR / name).read_bytes(), (data_io.CLIENT_DB / name).read_bytes())

    def test_running_the_tool_again_changes_nothing(self):
        result = subprocess.run([sys.executable, str(ROOT / "tools/attributes/rework_attributes.py")],
                                capture_output=True, text=True, encoding="utf-8", check=True)
        self.assertEqual("Nothing to change.", result.stdout.strip())


if __name__ == "__main__":
    unittest.main()

# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the linen cloth drops (docs/loot_design.md, "Humanoid cloth").

* Linen comes from the two cloth tables only: scarce (1-2) and common (1-3).
* Every hostile humanoid up to level 10, humanoid undead included, links exactly one of them.
* Nothing else that fights players (beasts, demons) links one.

A new hostile unit up to level 10 fails here until it links a cloth table or is listed in NOT_HUMANOID.
Skips rather than fails when protoc or the data submodules are unavailable.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))

EDITOR = ROOT / "data/editor/data"

LINEN = 68
SCARCE, COMMON = 32, 70
CLOTH = {SCARCE, COMMON}
MAX_LEVEL = 10

PLAYER_FACTION = 9
BEASTS_FACTION = 5
# Friendly until a trigger turns them on the player.
TURNS_HOSTILE = {129, 130}    # Tollmaster Brask and his Toll Thugs
NOT_HUMANOID = {
    122,    # Duskling (pet)
    123,    # Gloomling (pet)
    135,    # Furrow Duskling
    136,    # Harrow, the Field-Haunt
}
# Sparring partners of the training yard; they are not killed for loot.
TRAINING_PARTNERS = {42, 43}


class HumanoidClothDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            modules = load_modules(ROOT)
        except (FileNotFoundError, OSError, SystemExit) as exc:
            raise unittest.SkipTest(f"protoc unavailable: {exc}")
        if not (EDITOR / "unit_loot.data").is_file():
            raise unittest.SkipTest("data/editor is not checked out")

        import importlib

        def load(name, cls_name):
            module = modules.get(name) or importlib.import_module(f"{name}_pb2")
            message = getattr(module, cls_name)()
            message.ParseFromString((EDITOR / f"{name}.data").read_bytes())
            return {entry.id: entry for entry in message.entry}

        cls.units = load("units", "Units")
        cls.tables = {"unit_loot": load("unit_loot", "UnitLoot")}
        for name, cls_name in (("object_loot", "ObjectLoot"), ("item_loot", "ItemLoot"),
                               ("skinning_loot", "SkinningLoot")):
            if (EDITOR / f"{name}.data").is_file():
                cls.tables[name] = load(name, cls_name)
        cls.factions = load("faction_templates", "FactionTemplates")

    def linked_tables(self, unit):
        # Same rule as CreatureAIDeathState: the legacy field only counts while the list is empty.
        return list(unit.unitlootentries) or [unit.unitlootentry]

    def is_hostile_humanoid(self, unit):
        if unit.id in TURNS_HOSTILE:
            return True
        if unit.id in NOT_HUMANOID | TRAINING_PARTNERS:
            return False
        template = self.factions[unit.factionTemplate]
        return PLAYER_FACTION in template.enemies and template.faction != BEASTS_FACTION

    def test_only_the_cloth_tables_hold_linen(self):
        holders = {(name, entry.id) for name, table in self.tables.items() for entry in table.values()
                   for group in entry.groups for definition in group.definitions if definition.item == LINEN}
        self.assertEqual({("unit_loot", SCARCE), ("unit_loot", COMMON)}, holders)

    def test_cloth_tables_hold_nothing_but_linen(self):
        chances = {}
        for table_id, max_count in ((SCARCE, 2), (COMMON, 3)):
            entry = self.tables["unit_loot"][table_id]
            definitions = [d for group in entry.groups for d in group.definitions]
            self.assertEqual([(LINEN, 1, max_count, 0)],
                             [(d.item, d.mincount, d.maxcount, d.condition) for d in definitions], entry.name)
            self.assertEqual((0, 0), (entry.minmoney, entry.maxmoney), entry.name)
            chances[table_id] = definitions[0].dropchance
        self.assertGreater(chances[SCARCE], 0.0)    # 0 would mean "always" for a lone definition
        self.assertGreater(chances[COMMON], chances[SCARCE])

    def test_every_humanoid_up_to_level_10_drops_cloth(self):
        humanoids = [u for u in self.units.values() if u.minlevel <= MAX_LEVEL and self.is_hostile_humanoid(u)]
        self.assertTrue(humanoids)
        wrong = [f"{u.id} {u.name}" for u in humanoids if len(CLOTH.intersection(self.linked_tables(u))) != 1]
        self.assertEqual([], wrong, "link exactly one cloth table, or list the unit in NOT_HUMANOID")

    def test_nothing_but_humanoids_drops_cloth(self):
        wrong = [f"{u.id} {u.name}" for u in self.units.values()
                 if CLOTH.intersection(self.linked_tables(u)) and not self.is_hostile_humanoid(u)]
        self.assertEqual([], wrong)


if __name__ == "__main__":
    unittest.main()

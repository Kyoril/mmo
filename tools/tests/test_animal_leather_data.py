# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the leather drops (docs/loot_design.md, "Animal leather").

* Every animal links exactly one of the two leather tables: 1-4 up to level 4, 5+ from level 5 on.
* Leather and scraps share one group, so a corpse never holds both.
* Three scraps combine into one light leather. The spell takes them as reagents; the item itself must not
  be used up on top of that.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))

EDITOR = ROOT / "data/editor/data"

SCRAPS, LEATHER = 362, 363
COMBINE = 2009
LOW, HIGH = 79, 80
TABLES = {LOW, HIGH}
HIGH_LEVEL = 5

ANIMAL_FACTIONS = {5, 6}    # Beasts, cellar rats. Livestock (13) cannot be attacked.
ON_USE = 0
CREATE_ITEM = 21


class AnimalLeatherDataTest(unittest.TestCase):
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
        cls.loot = load("unit_loot", "UnitLoot")
        cls.items = load("items", "Items")
        cls.spells = load("spells", "Spells")
        cls.factions = load("faction_templates", "FactionTemplates")

    def is_animal(self, unit):
        template = self.factions.get(unit.factionTemplate)
        return template is not None and template.faction in ANIMAL_FACTIONS

    def test_every_animal_links_the_leather_table_of_its_level(self):
        animals = [u for u in self.units.values() if self.is_animal(u)]
        self.assertTrue(animals)
        wrong = [f"{u.id} {u.name}" for u in animals
                 if [t for t in u.unitlootentries if t in TABLES] != [HIGH if u.minlevel >= HIGH_LEVEL else LOW]]
        self.assertEqual([], wrong)

    def test_nothing_but_animals_drops_leather(self):
        wrong = [f"{u.id} {u.name}" for u in self.units.values()
                 if TABLES.intersection(u.unitlootentries) and not self.is_animal(u)]
        self.assertEqual([], wrong)

    def test_leather_and_scraps_exclude_each_other(self):
        for table_id, max_leather in ((LOW, 1), (HIGH, 3)):
            entry = self.loot[table_id]
            self.assertEqual(1, len(entry.groups), entry.name)
            self.assertEqual((0, 0), (entry.minmoney, entry.maxmoney), entry.name)
            drops = {d.item: d for d in entry.groups[0].definitions}
            self.assertEqual({SCRAPS, LEATHER}, set(drops), entry.name)
            self.assertEqual((1, max_leather), (drops[LEATHER].mincount, drops[LEATHER].maxcount), entry.name)
            self.assertGreater(drops[LEATHER].dropchance, 0.0)
            self.assertGreater(drops[SCRAPS].dropchance, drops[LEATHER].dropchance, entry.name)

        def leather_chance(table_id):
            return next(d.dropchance for d in self.loot[table_id].groups[0].definitions if d.item == LEATHER)

        self.assertGreater(leather_chance(HIGH), leather_chance(LOW))

    def test_three_scraps_become_one_light_leather(self):
        for item_id in (SCRAPS, LEATHER):
            self.assertGreater(self.items[item_id].maxstack, 1, self.items[item_id].name)

        uses = [(s.spell, s.trigger, s.charges) for s in self.items[SCRAPS].spells]
        self.assertEqual([(COMBINE, ON_USE, 0)], uses, "charges would use up a fourth scrap")

        spell = self.spells[COMBINE]
        self.assertEqual([(SCRAPS, 3)], [(r.item, r.count) for r in spell.reagents])
        self.assertEqual([(CREATE_ITEM, LEATHER, 1)], [(e.type, e.itemtype, e.basepoints) for e in spell.effects])


if __name__ == "__main__":
    unittest.main()

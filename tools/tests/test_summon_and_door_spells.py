# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards two spells whose rules are unit tested, but which depend on their data.

* Raise Skeletons summons three temporary skeletons, at most five at a time, the oldest making room,
  and the necromancer casts it early in a fight.
* Every class can open doors from level 1, at once.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))
EDITOR = ROOT / "data/editor/data"

EFFECT_OPEN_LOCK = 30
EFFECT_SUMMON_PET = 43
REPLACE_OLDEST = 0
RAISE_SKELETONS, NECROMANCER, RISEN_SKELETON = 300, 121, 120
OPEN_DOOR, DOOR_LOCK = 235, 3


class SummonAndDoorSpellsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import compile_proto_modules
            compile_proto_modules(ROOT)
        except (FileNotFoundError, OSError, SystemExit) as exc:
            raise unittest.SkipTest(f"protoc unavailable: {exc}")
        if not (EDITOR / "spells.data").is_file():
            raise unittest.SkipTest("the data submodules are not checked out")

        def load(module, message):
            entries = getattr(importlib.import_module(f"{module}_pb2"), message)()
            entries.ParseFromString((EDITOR / f"{module}.data").read_bytes())
            return {entry.id: entry for entry in entries.entry}

        cls.spells = load("spells", "Spells")
        cls.units = load("units", "Units")
        cls.classes = load("classes", "Classes")

    def test_raise_skeletons_summons_a_limited_swarm(self):
        effects = [e for e in self.spells[RAISE_SKELETONS].effects if e.type == EFFECT_SUMMON_PET]
        self.assertEqual(len(effects), 1)
        effect = effects[0]
        self.assertEqual(effect.summonunit, RISEN_SKELETON)
        self.assertIn(RISEN_SKELETON, self.units)
        self.assertEqual(effect.basepoints, 3)
        self.assertEqual(effect.pet_max_count, 5)
        self.assertEqual(effect.pet_limit_policy, REPLACE_OLDEST)

    def test_the_necromancer_raises_skeletons_early(self):
        casts = [s for s in self.units[NECROMANCER].creaturespells if s.spellid == RAISE_SKELETONS]
        self.assertEqual(len(casts), 1)
        self.assertLessEqual(casts[0].maxinitialcooldown, 2000)

    def test_every_class_opens_doors_from_the_start(self):
        spell = self.spells[OPEN_DOOR]
        self.assertEqual(spell.casttime, 0)
        self.assertIn((EFFECT_OPEN_LOCK, DOOR_LOCK), [(e.type, e.miscvaluea) for e in spell.effects])
        for entry in self.classes.values():
            with self.subTest(entry.name):
                self.assertTrue(any(s.spell == OPEN_DOOR and s.level <= 1 for s in entry.spells))


if __name__ == "__main__":
    unittest.main()

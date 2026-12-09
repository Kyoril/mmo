# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the spear weapon subclass and (in later tasks) the spear items.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))

EDITOR_DATA = ROOT / "data/editor/data"
CLIENT_DB = ROOT / "data/client/ClientDB"

SPEAR_SUBCLASS = 28
TWO_HANDED_SWORD_SUBCLASS = 2
SPEAR_PROFICIENCY = 15
SPEARS_SPELL = 137
WARRIOR_CLASS = 1


def subprocess_errors():
    import subprocess
    return subprocess.CalledProcessError


class SpearItemsTest(unittest.TestCase):
    modules = None

    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            cls.modules = load_modules(ROOT)
            cls.subclasses = cls.load_editor("item_subclasses")
            cls.classes = cls.load_editor("classes")
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess_errors()) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")

    @classmethod
    def load_editor(cls, name):
        return cls._load(EDITOR_DATA, name)

    @classmethod
    def load_client(cls, name):
        return cls._load(CLIENT_DB, name)

    @classmethod
    def _load(cls, directory, name):
        # The message holder is the CamelCase plural of the file name, e.g. item_subclasses -> ItemSubclasses.
        holder = "".join(part.capitalize() for part in name.split("_"))
        module = importlib.import_module(f"{name}_pb2")
        return getattr(module, holder).FromString((directory / f"{name}.data").read_bytes())

    def subclass(self, subclass_id):
        return next((entry for entry in self.subclasses.entry if entry.id == subclass_id), None)

    def test_spear_subclass(self):
        spear = self.subclass(SPEAR_SUBCLASS)
        self.assertIsNotNone(spear, "item subclass 28 (Spear) is missing")
        self.assertEqual(spear.name, "Spear")
        self.assertEqual(spear.itemclass, 1)
        self.assertEqual(spear.requiredproficiency, SPEAR_PROFICIENCY)
        self.assertAlmostEqual(spear.melee_reach_bonus, 1.5)

        sword = self.subclass(TWO_HANDED_SWORD_SUBCLASS)
        self.assertEqual(spear.readyanimation, sword.readyanimation)
        self.assertEqual(spear.swing_sound, sword.swing_sound)
        self.assertEqual(list(spear.impact_sounds), list(sword.impact_sounds))
        self.assertEqual(spear.crit_layer_sound, sword.crit_layer_sound)
        self.assertEqual(spear.miss_sound, sword.miss_sound)
        self.assertEqual(spear.parry_sound, sword.parry_sound)
        # The player rigs have no thrust or two-handed attack clip (only Attack_1H_01/02 and
        # UnarmedAttack01), so like the other two-handers the spear falls back to the unarmed attack.
        self.assertEqual(list(spear.attackanimation), [])

    def test_only_warriors_learn_spears(self):
        learners = [entry.id for entry in self.classes.entry if any(spell.spell == SPEARS_SPELL for spell in entry.spells)]
        self.assertEqual(learners, [WARRIOR_CLASS])

    def test_client_db_mirrors_the_editor(self):
        self.assertEqual((CLIENT_DB / "item_subclasses.data").read_bytes(),
                         (EDITOR_DATA / "item_subclasses.data").read_bytes(),
                         "ClientDB/item_subclasses.data drifted from the editor copy")


if __name__ == "__main__":
    unittest.main()

# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the item requirements of spells (SpellEntry.itemclass / itemsubclassmask).

* itemclass 0 means "no requirement"; any other value must be an existing item class.
* Every set bit of itemsubclassmask (1 << subclass id) must be a subclass of that item class.
* The editor and ClientDB copies of spells.data are byte-identical.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-spell-designer/scripts"))

EDITOR_SPELLS = ROOT / "data/editor/data/spells.data"
CLIENT_SPELLS = ROOT / "data/client/ClientDB/spells.data"


class SpellWeaponRequirementsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            modules = load_modules(ROOT)
            data = ROOT / "data/editor/data"
            cls.spells = modules["spells"].Spells.FromString((data / "spells.data").read_bytes())
            cls.classes = modules["item_classes"].ItemClasses.FromString((data / "item_classes.data").read_bytes())
            cls.subclasses = modules["item_subclasses"].ItemSubclasses.FromString(
                (data / "item_subclasses.data").read_bytes())
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess_errors()) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.class_ids = {entry.id for entry in cls.classes.entry}
        cls.subclass_class = {entry.id: entry.itemclass for entry in cls.subclasses.entry}

    def test_item_requirements_use_existing_classes_and_their_subclasses(self):
        problems = []
        for spell in self.spells.entry:
            if spell.itemclass == 0:
                continue
            if spell.itemclass not in self.class_ids:
                problems.append(f"spell {spell.id} ({spell.name}): unknown item class {spell.itemclass}")
                continue
            for bit in range(32):
                if not spell.itemsubclassmask & (1 << bit):
                    continue
                owner = self.subclass_class.get(bit)
                if owner != spell.itemclass:
                    problems.append(f"spell {spell.id} ({spell.name}): mask bit {bit} is "
                                    f"{'no subclass' if owner is None else f'a subclass of class {owner}'}, "
                                    f"spell requires class {spell.itemclass}")
        self.assertEqual(problems, [], "\n" + "\n".join(problems))

    def test_proficiency_spells_have_no_item_requirement(self):
        # A proficiency passive (effect type 52) grants the right to use a weapon; requiring the weapon
        # to be equipped would make it unlearnable in effect.
        proficiency_effect = 52
        problems = []
        for spell in self.spells.entry:
            if spell.itemclass != 0 and any(effect.type == proficiency_effect for effect in spell.effects):
                problems.append(f"spell {spell.id} ({spell.name}): proficiency spell requires item class "
                                f"{spell.itemclass}, mask {spell.itemsubclassmask:#x}")
        self.assertEqual(problems, [], "\n" + "\n".join(problems))

    def test_client_db_mirrors_the_editor(self):
        self.assertEqual(CLIENT_SPELLS.read_bytes(), EDITOR_SPELLS.read_bytes(),
                         "ClientDB/spells.data drifted from the editor copy")


def subprocess_errors():
    import subprocess
    return subprocess.CalledProcessError


if __name__ == "__main__":
    unittest.main()

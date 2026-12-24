# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards that every weapon and shield can be seen on a character and looks like no other one.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))
sys.path.insert(0, str(ROOT / "tools/world"))

EDITOR_DATA = ROOT / "data/editor/data"
CLIENT_ROOT = ROOT / "data/client"

WEAPON_CLASS = 1
SHIELD_TYPE = 14
PLAYER_MODELS = (7, 8, 101, 102)
RIGHT_HAND_BONES = ("hand_r", "Weapon_R")
HUMAN_RIGS = (
    "Models/Character/Human/Male/HumanMale.skel",
    "Models/Character/Human/Female/HumanFemale_V2.skel",
)
WEAPON_MERCHANTS = 4
# The plain weapons for level 3: they are sold, nothing drops them.
LEVEL_3_WEAPONS = range(108, 116)


class WeaponLooksTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            load_modules(ROOT)
            cls.items = {entry.id: entry for entry in cls.load("items", "Items")}
            cls.displays = {entry.id: entry for entry in cls.load("item_displays", "ItemDisplayData", "item_display")}
            cls.vendors = {entry.id: entry for entry in cls.load("vendors", "Vendors")}
            cls.models = cls.load("model_data", "ModelDatas")
            cls.subclasses = {entry.id: entry for entry in cls.load("item_subclasses", "ItemSubclasses")}
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.weapons = [item for item in cls.items.values()
                       if item.itemclass == WEAPON_CLASS or item.inventorytype == SHIELD_TYPE]

    @staticmethod
    def load(name, holder, module=None):
        message = getattr(importlib.import_module(f"{module or name}_pb2"), holder)
        return message.FromString((EDITOR_DATA / f"{name}.data").read_bytes()).entry

    def variant(self, item, model):
        matches = [v for v in self.displays[item.displayid].variants if v.mesh and v.model in (0, model)]
        self.assertEqual(len(matches), 1, f"{item.name} needs exactly one mesh on model {model}")
        return matches[0]

    def test_every_weapon_is_visible_on_every_player_model(self):
        from worldkit.formats.hmsh import parse_hmsh

        for item in self.weapons:
            for model in PLAYER_MODELS:
                with self.subTest(item=item.name, model=model):
                    variant = self.variant(item, model)
                    path = CLIENT_ROOT / variant.mesh
                    self.assertTrue(path.is_file(), f"mesh {variant.mesh} missing")
                    for sub_mesh in parse_hmsh(path).submeshes:
                        material = variant.material_overrides.get(sub_mesh.name, sub_mesh.material)
                        self.assertTrue((CLIENT_ROOT / material).is_file(), f"material {material} missing")
                        self.assertNotEqual(material, "Models/Default.hmat", "shows the placeholder grid")

    def test_drawn_weapon_is_held(self):
        for item in self.weapons:
            for model in PLAYER_MODELS:
                with self.subTest(item=item.name, model=model):
                    variant = self.variant(item, model)
                    self.assertTrue(variant.HasField("attached_bone_drawn"))
                    self.assertNotEqual(variant.attached_bone_drawn.bone_name, "Back_M")

    def test_human_rigs_have_the_clips_of_every_weapon(self):
        # A clip the rig lacks is skipped silently and the wielder raises the fists, weapon in hand.
        clips = set()
        for item in self.weapons:
            subclass = self.subclasses[item.subclass]
            clips.update(subclass.attackanimation)
            clips.update([subclass.readyanimation] if subclass.readyanimation else [])
        self.assertIn("2HReady", clips)

        for rig in HUMAN_RIGS:
            data = (CLIENT_ROOT / rig).read_bytes()
            for clip in sorted(clips):
                with self.subTest(rig=rig, clip=clip):
                    self.assertTrue(bytes([len(clip)]) + clip.encode("ascii") in data, "the rig lacks this clip")

    def test_displays_name_the_weapon_a_creature_fights_with(self):
        # A creature has no item, the display of its weapon is all the client knows. Without the
        # subclass it punches with the weapon in its hand.
        for item in self.weapons:
            with self.subTest(item=item.name):
                expected = item.subclass if item.itemclass == WEAPON_CLASS else 0
                self.assertEqual(self.displays[item.displayid].weapon_subclass, expected)

        for model in self.models:
            for display in (self.displays[i] for i in model.item_displays):
                if any(v.attached_bone_drawn.bone_name in RIGHT_HAND_BONES for v in display.variants
                       if v.HasField("attached_bone_drawn")):
                    with self.subTest(model=model.name, display=display.name):
                        self.assertNotEqual(display.weapon_subclass, 0)

    def test_no_two_weapons_look_the_same(self):
        for model in PLAYER_MODELS:
            looks = {}
            for item in self.weapons:
                with self.subTest(item=item.name, model=model):
                    variant = self.variant(item, model)
                    look = (variant.mesh, tuple(sorted(variant.material_overrides.items())))
                    self.assertNotIn(look, looks, f"looks like {looks.get(look)}")
                    looks[look] = item.name

    def test_no_two_weapons_share_a_bag_icon(self):
        icons = {}
        for item in self.weapons:
            with self.subTest(item=item.name):
                icon = self.displays[item.displayid].icon
                self.assertTrue((CLIENT_ROOT / icon).is_file(), f"icon {icon} missing")
                self.assertNotIn(icon.lower(), icons, f"same icon as {icons.get(icon.lower())}")
                icons[icon.lower()] = item.name

    def test_level_3_weapons_are_sold(self):
        sold = {entry.item for entry in self.vendors[WEAPON_MERCHANTS].items if entry.isactive}
        for item in LEVEL_3_WEAPONS:
            with self.subTest(item=self.items[item].name):
                self.assertIn(item, sold)
                self.assertGreater(self.items[item].buyprice, self.items[item].sellprice)


if __name__ == "__main__":
    unittest.main()

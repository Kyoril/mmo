# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the two-handed swords, axes and maces: values, models, swing animation and loot.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))

EDITOR_DATA = ROOT / "data/editor/data"
CLIENT_ROOT = ROOT / "data/client"
CLIENT_DB = CLIENT_ROOT / "ClientDB"

SWORD, MACE, AXE = 2, 4, 6
TWO_HANDED_WEAPON = 17
STAT_STAMINA, STAT_STRENGTH = 64, 65
DEDE_LOCALE = 1
SWING_CLIP = "Attack_1H_01"
HUMAN_RIGS = [
    "Models/Character/Human/Female/HumanFemale_V2.skel",
    "Models/Character/Human/Male/HumanMale.skel",
]
WEAPONS = "Models/Character/Items/Weapons/"
MESHES = {SWORD: WEAPONS + "Greatsword_01.hmsh", AXE: WEAPONS + "Greataxe_01.hmsh", MACE: WEAPONS + "Maul_01.hmsh"}

CINDERFANG = 42
CINDERFANG_EQUIP_SPELL, CINDERFANG_DAMAGE_SPELL = 53, 54
DONE_MELEE_AUTO = 0x4

# name, deDE, subclass, quality, itemlevel, requiredlevel, min, max, delay, strength, stamina, bonding, buy, sell, durability
NEW_WEAPONS = [
    ("Kingsroad Greatsword", "Königsstraßen-Großschwert", SWORD, 2, 11, 6, 14, 25, 3000, 2, 1, 2, 0, 600, 45),
    ("Poacher's Greataxe", "Wilderer-Spaltaxt", AXE, 2, 12, 7, 17, 31, 3400, 2, 2, 2, 0, 640, 45),
    ("Westwatch Warhammer", "Westwacht-Kriegshammer", MACE, 2, 13, 8, 18, 33, 3500, 3, 1, 2, 0, 680, 50),
    ("Cinderfang Axe", "Aschenzahn-Axt", AXE, 3, 15, 10, 24, 43, 3500, 4, 3, 1, 3800, 760, 65),
]


class TwoHandWeaponsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            load_modules(ROOT)
            cls.items = cls.load("items", "Items")
            cls.displays = {entry.id: entry for entry in cls.load("item_displays", "ItemDisplayData", "item_display")}
            cls.subclasses = {entry.id: entry for entry in cls.load("item_subclasses", "ItemSubclasses")}
            cls.spells = {entry.id: entry for entry in cls.load("spells", "Spells")}
            cls.loot = {entry.id: entry for entry in cls.load("unit_loot", "UnitLoot")}
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")

    @staticmethod
    def load(name, holder, module=None):
        message = getattr(importlib.import_module(f"{module or name}_pb2"), holder)
        return message.FromString((EDITOR_DATA / f"{name}.data").read_bytes()).entry

    def item(self, name):
        matches = [entry for entry in self.items if entry.name == name]
        self.assertEqual(len(matches), 1, f"expected exactly one item named {name}")
        return matches[0]

    def test_values(self):
        for (name, german, subclass, quality, level, required, low, high, delay, strength, stamina,
             bonding, buy, sell, durability) in NEW_WEAPONS:
            with self.subTest(item=name):
                item = self.item(name)
                self.assertEqual(
                    (item.itemclass, item.subclass, item.inventorytype, item.quality, item.itemlevel, item.requiredlevel),
                    (1, subclass, TWO_HANDED_WEAPON, quality, level, required))
                self.assertEqual((item.damage.mindmg, item.damage.maxdmg, item.damage.type, item.delay), (low, high, 0, delay))
                self.assertEqual({stat.type: stat.value for stat in item.stats},
                                 {STAT_STRENGTH: strength, STAT_STAMINA: stamina})
                self.assertEqual((item.bonding, item.buyprice, item.sellprice, item.durability), (bonding, buy, sell, durability))
                self.assertEqual({loc.locale for loc in item.name_loc}, {1, 2, 3, 4})
                self.assertEqual([loc.value for loc in item.name_loc if loc.locale == DEDE_LOCALE], [german])

    def test_every_two_hander_is_visible(self):
        two_handers = [item for item in self.items if item.itemclass == 1 and item.subclass in MESHES]
        self.assertGreaterEqual(len(two_handers), 8)
        for item in two_handers:
            with self.subTest(item=item.name):
                display = self.displays[item.displayid]
                self.assertTrue((CLIENT_ROOT / display.icon).is_file(), f"icon {display.icon} missing")
                self.assertTrue(display.variants, "display has no variants")
                for variant in display.variants:
                    self.assertEqual(variant.mesh, MESHES[item.subclass])
                    self.assertTrue((CLIENT_ROOT / variant.mesh).is_file(), f"mesh {variant.mesh} missing")
                    self.assertEqual(variant.attached_bone_drawn.bone_name, "hand_r")
                    self.assertEqual(variant.attached_bone_sheath.bone_name, "Back_M")
                    # The axe is turned by 180 degrees in the hand: otherwise its back leads the swing.
                    self.assertEqual(variant.attached_bone_drawn.rotation_z > 0, item.subclass == AXE)

    def test_two_handers_swing_like_weapons(self):
        for subclass in MESHES:
            self.assertEqual(list(self.subclasses[subclass].attackanimation), [SWING_CLIP])
        # A clip the rig lacks is skipped silently and the wielder punches with the weapon in hand.
        for rig in HUMAN_RIGS:
            self.assertIn(bytes([len(SWING_CLIP)]) + SWING_CLIP.encode("ascii"), (CLIENT_ROOT / rig).read_bytes(), rig)

    def test_cinderfang_burns(self):
        item = self.item("Cinderfang Axe")
        self.assertEqual(item.id, CINDERFANG)
        self.assertEqual([(spell.spell, spell.trigger) for spell in item.spells], [(CINDERFANG_EQUIP_SPELL, 1)])
        equip, damage = self.spells[CINDERFANG_EQUIP_SPELL], self.spells[CINDERFANG_DAMAGE_SPELL]
        self.assertEqual((equip.procflags, equip.procchance), (DONE_MELEE_AUTO, 18))
        self.assertEqual([effect.triggerspell for effect in equip.effects], [CINDERFANG_DAMAGE_SPELL])
        self.assertEqual([effect.basepoints for effect in damage.effects], [55])
        self.assertEqual({loc.locale for loc in equip.description_loc}, {1, 2, 3, 4})
        for text in [equip.description] + [loc.value for loc in equip.description_loc]:
            self.assertIn("18%", text)
            self.assertIn("55", text)

    def test_loot(self):
        greens = {definition.item: definition for definition in self.loot[18].groups[0].definitions}
        for name in ("Kingsroad Greatsword", "Poacher's Greataxe", "Westwatch Warhammer"):
            definition = greens.get(self.item(name).id)
            self.assertIsNotNone(definition, f"{name} missing from loot 18")
            self.assertAlmostEqual(definition.dropchance, 5.0, places=4)
            self.assertTrue(definition.isactive)
        boss = {definition.item: definition for definition in self.loot[28].groups[0].definitions}
        self.assertIn(CINDERFANG, boss)
        self.assertEqual({definition.dropchance for definition in boss.values()}, {boss[CINDERFANG].dropchance})

    def test_client_db_mirrors_the_editor(self):
        for name in ("item_subclasses", "item_displays", "spells"):
            self.assertEqual((CLIENT_DB / f"{name}.data").read_bytes(), (EDITOR_DATA / f"{name}.data").read_bytes(),
                             f"ClientDB/{name}.data drifted from the editor copy")


if __name__ == "__main__":
    unittest.main()

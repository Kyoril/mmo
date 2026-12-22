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
DEDE_LOCALE = 1
STAT_STAMINA = 64
STAT_STRENGTH = 65
SPEAR_MESHES = {
    "Spear_01": "Models/Character/Items/Weapons/Spear_01.hmsh",
    "Spear_Winged_01": "Models/Character/Items/Weapons/Spear_Winged_01.hmsh",
    "Glaive_01": "Models/Character/Items/Weapons/Glaive_01.hmsh",
    "Militia_Spear": "Models/Character/Items/Weapons/Militia_Spear.hmsh",
    "Pikemans_Spear": "Models/Character/Items/Weapons/Pikemans_Spear.hmsh",
    "Kingsroad_Pike": "Models/Character/Items/Weapons/Kingsroad_Pike.hmsh",
    "Westwatch_Halberd": "Models/Character/Items/Weapons/Westwatch_Halberd.hmsh",
    "Marrowpiercer": "Models/Character/Items/Weapons/Marrowpiercer.hmsh",
}
CLIENT_ROOT = ROOT / "data/client"
SPEAR_ATTACK_CLIPS = ["Attack_2HSpear_01", "Attack_2HSpear_02"]
SPEAR_READY_CLIP = "SpearAttackReady"
HUMAN_RIGS = [
    "Models/Character/Human/Female/HumanFemale_V2.skel",
    "Models/Character/Human/Male/HumanMale.skel",
]

# Marrowpiercer's equip effect "Schwungstoß": a passive proc aura on melee auto-attack hits.
MARROW_EQUIP_SPELL = 1156
MARROW_DAMAGE_SPELL = 1157
MARROW_HASTE_SPELL = 1158
ON_EQUIP = 1
ATTR_PASSIVE = 0x40
DONE_MELEE_AUTO = 0x4
AURA_PROC_TRIGGER = 12
AURA_MOD_ATTACK_SPEED = 3
EFFECT_SCHOOL_DAMAGE = 2
TARGET_CASTER = 0
TARGET_ENEMY = 5
TARGET_INSTIGATOR = 18

# name, deDE, mesh, quality, itemlevel, requiredlevel, min, max, delay, (strength, stamina), bonding, buy, sell, durability
SPEARS = [
    ("Worn Spear", "Abgenutzter Speer", "Spear_01", 1, 0, 0, 2, 5, 2600, (0, 0), 0, 85, 7, 25),
    ("Militia Spear", "Milizspeer", "Militia_Spear", 1, 3, 1, 3, 6, 2600, (0, 0), 0, 450, 45, 28),
    ("Pikeman's Spear", "Pikenierspeer", "Pikemans_Spear", 1, 6, 3, 4, 8, 2600, (0, 0), 0, 520, 52, 30),
    ("Ashwood Glaive", "Eschenholzglefe", "Glaive_01", 1, 6, 3, 5, 9, 2800, (0, 0), 0, 560, 56, 32),
    ("Kingsroad Pike", "Königsstraßenpike", "Kingsroad_Pike", 2, 11, 6, 12, 22, 2600, (2, 1), 2, 0, 600, 45),
    ("Wingblade Spear", "Flügelklingenspeer", "Spear_Winged_01", 2, 12, 7, 13, 25, 2700, (2, 2), 2, 0, 640, 45),
    ("Westwatch Halberd", "Westwacht-Hellebarde", "Westwatch_Halberd", 2, 13, 8, 15, 27, 2900, (3, 1), 2, 0, 680, 50),
    ("Marrowpiercer", "Markdurchbohrer", "Marrowpiercer", 3, 15, 10, 19, 35, 2800, (4, 3), 1, 3800, 760, 65),
]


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
            cls.items = cls.load_editor("items")
            cls.displays = cls.load_editor("item_displays")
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
        # The message holder is the CamelCase plural of the file name (item_subclasses -> ItemSubclasses),
        # except where the proto file is named differently from the data file.
        module_name, holder = {
            "item_displays": ("item_display", "ItemDisplayData"),
        }.get(name, (name, "".join(part.capitalize() for part in name.split("_"))))
        module = importlib.import_module(f"{module_name}_pb2")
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
        self.assertEqual(spear.swing_sound, sword.swing_sound)
        self.assertEqual(list(spear.impact_sounds), list(sword.impact_sounds))
        self.assertEqual(spear.crit_layer_sound, sword.crit_layer_sound)
        self.assertEqual(spear.miss_sound, sword.miss_sound)
        self.assertEqual(spear.parry_sound, sword.parry_sound)
        self.assertEqual(list(spear.attackanimation), SPEAR_ATTACK_CLIPS)
        self.assertEqual(spear.readyanimation, SPEAR_READY_CLIP)

    def test_human_rigs_have_the_spear_clips(self):
        # A clip the rig lacks is skipped silently and the wielder punches with the spear in hand.
        for rig in HUMAN_RIGS:
            data = (CLIENT_ROOT / rig).read_bytes()
            for clip in SPEAR_ATTACK_CLIPS + [SPEAR_READY_CLIP]:
                with self.subTest(rig=rig, clip=clip):
                    self.assertIn(bytes([len(clip)]) + clip.encode("ascii"), data)

    def test_only_warriors_learn_spears(self):
        learners = [entry.id for entry in self.classes.entry if any(spell.spell == SPEARS_SPELL for spell in entry.spells)]
        self.assertEqual(learners, [WARRIOR_CLASS])

    def test_spear_items(self):
        for (name, de_name, mesh, quality, ilvl, req, dmin, dmax, delay, stats, bonding, buy, sell, durability) in SPEARS:
            with self.subTest(item=name):
                matches = [entry for entry in self.items.entry if entry.name == name]
                self.assertEqual(len(matches), 1, f"expected exactly one item named {name}")
                item = matches[0]
                self.assertEqual(item.itemclass, 1)
                self.assertEqual(item.subclass, SPEAR_SUBCLASS)
                self.assertEqual(item.inventorytype, 17)
                self.assertEqual(item.quality, quality)
                self.assertEqual(item.itemlevel, ilvl)
                self.assertEqual(item.requiredlevel, req)
                self.assertAlmostEqual(item.damage.mindmg, dmin)
                self.assertAlmostEqual(item.damage.maxdmg, dmax)
                self.assertEqual(item.damage.type, 0)
                self.assertEqual(item.delay, delay)
                expected_stats = {}
                if stats[0]:
                    expected_stats[STAT_STRENGTH] = stats[0]
                if stats[1]:
                    expected_stats[STAT_STAMINA] = stats[1]
                self.assertEqual({stat.type: stat.value for stat in item.stats}, expected_stats)
                self.assertEqual(item.bonding, bonding)
                self.assertEqual(item.buyprice, buy)
                self.assertEqual(item.sellprice, sell)
                self.assertEqual(item.durability, durability)
                self.assertEqual(item.maxstack, 1)
                german = [loc.value for loc in item.name_loc if loc.locale == DEDE_LOCALE]
                self.assertEqual(german, [de_name])

                display = next((entry for entry in self.displays.entry if entry.id == item.displayid), None)
                self.assertIsNotNone(display, f"display {item.displayid} missing")
                self.assertTrue(display.icon, "display has no icon")
                self.assertTrue((CLIENT_ROOT / display.icon).is_file(), f"icon {display.icon} missing")
                self.assertTrue(display.variants, "display has no variants")
                for variant in display.variants:
                    self.assertEqual(variant.mesh, SPEAR_MESHES[mesh])
                    self.assertTrue((CLIENT_ROOT / variant.mesh).is_file(), f"mesh {variant.mesh} missing")
                    self.assertEqual(variant.attached_bone_drawn.bone_name, "hand_r")

    def test_spear_icons_are_distinct(self):
        icons = {}
        for spear in SPEARS:
            item = next(entry for entry in self.items.entry if entry.name == spear[0])
            display = next(entry for entry in self.displays.entry if entry.id == item.displayid)
            data = (CLIENT_ROOT / display.icon).read_bytes()
            self.assertNotIn(data, icons, f"{spear[0]} reuses the icon of {icons.get(data)}")
            icons[data] = spear[0]

    def item_id(self, name):
        return next(entry.id for entry in self.items.entry if entry.name == name)

    def loot_group(self, loot_id, group):
        loot = self.load_editor("unit_loot")
        entry = next((e for e in loot.entry if e.id == loot_id), None)
        self.assertIsNotNone(entry, f"loot entry {loot_id} missing")
        return {d.item: d for d in entry.groups[group].definitions}

    def test_spears_are_sold_and_dropped(self):
        vendors = self.load_editor("vendors")
        vendor = next(e for e in vendors.entry if e.id == 4)
        self.assertEqual(vendor.name, "Human Start Area - Weapon Vendor")
        sold = {i.item: i for i in vendor.items}
        for name in ("Militia Spear", "Pikeman's Spear", "Ashwood Glaive"):
            item = sold.get(self.item_id(name))
            self.assertIsNotNone(item, f"{name} is not sold by vendor 4")
            self.assertTrue(item.isactive)
            self.assertEqual(item.maxcount, 0)

        trash = self.loot_group(20, 0)
        worn = trash.get(self.item_id("Worn Spear"))
        self.assertIsNotNone(worn, "Worn Spear missing from loot 20")
        self.assertAlmostEqual(worn.dropchance, trash[self.item_id("Worn Shortsword")].dropchance, places=4)
        self.assertAlmostEqual(worn.dropchance, 15.89, places=2)

        greens = self.loot_group(18, 0)
        for name in ("Kingsroad Pike", "Wingblade Spear", "Westwatch Halberd"):
            definition = greens.get(self.item_id(name))
            self.assertIsNotNone(definition, f"{name} missing from loot 18")
            self.assertAlmostEqual(definition.dropchance, 5.0, places=4)

        boss = self.loot_group(29, 0)
        marrow = boss.get(self.item_id("Marrowpiercer"))
        self.assertIsNotNone(marrow, "Marrowpiercer missing from loot 29")
        others = {d.dropchance for item, d in boss.items() if item != marrow.item}
        self.assertEqual(others, {marrow.dropchance})

    def test_marrowpiercer_surging_thrust(self):
        marrow = next(entry for entry in self.items.entry if entry.name == "Marrowpiercer")
        self.assertEqual([(spell.spell, spell.trigger) for spell in marrow.spells], [(MARROW_EQUIP_SPELL, ON_EQUIP)])

        spells = {entry.id: entry for entry in self.load_editor("spells").entry}
        equip = spells[MARROW_EQUIP_SPELL]
        self.assertTrue(equip.attributes[0] & ATTR_PASSIVE)
        self.assertEqual(equip.procflags, DONE_MELEE_AUTO)
        self.assertEqual(equip.procchance, 15)
        self.assertEqual([(e.aura, e.triggerspell) for e in equip.effects],
                         [(AURA_PROC_TRIGGER, MARROW_DAMAGE_SPELL), (AURA_PROC_TRIGGER, MARROW_HASTE_SPELL)])
        self.assertEqual([e.targetb for e in equip.effects], [TARGET_INSTIGATOR, TARGET_CASTER])

        damage = spells[MARROW_DAMAGE_SPELL]
        self.assertEqual(damage.spellSchool, 0)
        self.assertEqual([(e.type, e.basepoints, e.targeta) for e in damage.effects], [(EFFECT_SCHOOL_DAMAGE, 45, TARGET_ENEMY)])

        haste = spells[MARROW_HASTE_SPELL]
        self.assertEqual(haste.duration, 6000)
        self.assertLessEqual(haste.stackamount, 1, "the haste buff must only refresh")
        self.assertEqual([(e.aura, e.basepoints, e.targeta) for e in haste.effects], [(AURA_MOD_ATTACK_SPEED, 15, TARGET_CASTER)])

        for spell in (equip, damage, haste):
            self.assertEqual({loc.locale for loc in spell.name_loc}, {1, 2, 3, 4}, spell.id)
            self.assertEqual([loc.value for loc in spell.name_loc if loc.locale == DEDE_LOCALE], ["Schwungstoß"])
            self.assertTrue((CLIENT_ROOT / spell.icon).is_file(), f"icon {spell.icon} missing")
        german = next(loc.value for loc in equip.description_loc if loc.locale == DEDE_LOCALE)
        self.assertIn("Euer", german)
        self.assertIn("15%", equip.description)
        self.assertIn("45", equip.description)

        self.assertEqual((CLIENT_DB / "spells.data").read_bytes(), (EDITOR_DATA / "spells.data").read_bytes())
        self.assertEqual((CLIENT_DB / "spell_visualizations.data").read_bytes(),
                         (EDITOR_DATA / "spell_visualizations.data").read_bytes())

    def test_client_db_mirrors_the_editor(self):
        for name in ("item_subclasses", "item_displays"):
            self.assertEqual((CLIENT_DB / f"{name}.data").read_bytes(),
                             (EDITOR_DATA / f"{name}.data").read_bytes(),
                             f"ClientDB/{name}.data drifted from the editor copy")


if __name__ == "__main__":
    unittest.main()

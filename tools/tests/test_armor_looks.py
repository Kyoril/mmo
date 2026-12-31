# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the armour up to level 10: every piece a player can get changes the look of every player
model, no two pieces of a slot look the same, and each armour type covers every slot.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import subprocess
import sys
import unittest
from collections import defaultdict
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))
sys.path.insert(0, str(ROOT / "tools/world"))

EDITOR_DATA = ROOT / "data/editor/data"
CLIENT_ROOT = ROOT / "data/client"

ARMOR_CLASS = 2
CLOTH, LEATHER, MAIL = 10, 11, 12
HEAD, SHOULDERS, CHEST, WAIST, CLOAK, ROBE = 1, 3, 5, 6, 16, 20
BODY_SLOTS = (1, 3, 5, 6, 7, 8, 9, 10)
MAX_LEVEL = 10
PLAYER_MESHES = {
    7: "Models/Character/Human/Female/HumanFemale_V2.hmsh",
    8: "Models/Character/Human/Male/HumanMale.hmsh",
    101: "Models/Character/Elf/Female/ElfFemale.hmsh",
    102: "Models/Character/Elf/Male/ElfMale.hmsh",
}
AVATARS = ("Human/Male/HumanMale", "Human/Female/HumanFemale", "Elf/Male/ElfMale", "Elf/Female/ElfFemale")

# Tops cut close to the body: they replace the body mesh and bring their own piece of skin.
CLOSE_TOPS = {"Garb_Robe", "Garb_Habit", "Garb_Coat", "Garb_Gown", "Garb_Mail"}
SKIN_OF_TOPS = {"Garb_Skin", "Garb_SkinArms"}
SHIRT_PARTS = {"Chest_Haven_Skin", "Chest_Haven_Citizen", "Chest_Haven_Kerchief", "Haven_Citizen_Belt",
               "Bandit_Jerkin", "Bandit_Belt", "Bandit_Sash", "Bandit_Harness"}
BELTS_OF_TOPS = {"Bandit_Belt", "Bandit_Sash", "Haven_Citizen_Belt", "Garb_Cord", "Garb_Sash", "Garb_SashClasp",
                 "Garb_SashKnot", "Garb_MailBelt"}

# Hoods with a shoulder cape and what they are worn over.
HOODS = ("Garb_Cowl", "Bandit_Hood")
UNDER_HOODS = ("Naked_Body", "Garb_Robe", "Garb_Habit", "Garb_Coat", "Garb_Gown", "Garb_Mantle", "Garb_Cape",
               "Garb_Mail", "Garb_MailCollar", "Chest_Haven_Citizen", "Bandit_Jerkin")


def cast(origins, directions, positions, triangles):
    """Distances along each ray to the triangles it meets, as (nearest, farthest); (inf, -inf) without a hit."""
    corner = positions[triangles[:, 0]]
    edge_a, edge_b = positions[triangles[:, 1]] - corner, positions[triangles[:, 2]] - corner
    nearest, farthest = np.full(len(origins), np.inf), np.full(len(origins), -np.inf)
    for start in range(0, len(origins), 256):
        rays = slice(start, start + 256)
        direction = np.broadcast_to(directions[rays][:, None], (len(origins[rays]), len(corner), 3))
        p = np.cross(direction, edge_b)
        det = (edge_a * p).sum(-1)
        inverse = 1.0 / np.where(np.abs(det) < 1e-12, np.inf, det)
        offset = origins[rays][:, None] - corner
        u = (offset * p).sum(-1) * inverse
        q = np.cross(offset, edge_a)
        v = (direction * q).sum(-1) * inverse
        distance = (edge_b * q).sum(-1) * inverse
        hit = (np.abs(det) >= 1e-12) & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1.0001) & (distance > 0)
        nearest[rays] = np.where(hit, distance, np.inf).min(1)
        farthest[rays] = np.where(hit, distance, -np.inf).max(1)
    return nearest, farthest


class ArmorLooksTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            from worldkit.formats.hmsh import parse_hmsh
            load_modules(ROOT)
            cls.items = {entry.id: entry for entry in cls.load("items", "Items")}
            cls.displays = {entry.id: entry for entry in cls.load("item_displays", "ItemDisplayData", "item_display")}
            cls.meshes = {model: {s.name: s for s in parse_hmsh(CLIENT_ROOT / path).submeshes}
                          for model, path in PLAYER_MESHES.items()}
            cls.parts = {model: set(meshes) for model, meshes in cls.meshes.items()}
            cls.models = cls.load("model_data", "ModelDatas")
            obtainable = cls.obtainable()
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")
        cls.armor = [item for item in cls.items.values()
                     if item.id in obtainable and item.itemclass == ARMOR_CLASS
                     and item.inventorytype in BODY_SLOTS + (CLOAK, ROBE) and item.requiredlevel <= MAX_LEVEL]

    @staticmethod
    def load(name, holder, module=None):
        message = getattr(importlib.import_module(f"{module or name}_pb2"), holder)
        return message.FromString((EDITOR_DATA / f"{name}.data").read_bytes()).entry

    @classmethod
    def obtainable(cls):
        """Items that are sold, dropped or given as a quest reward."""
        result = {i.item for vendor in cls.load("vendors", "Vendors") for i in vendor.items if i.isactive}
        for loot in cls.load("unit_loot", "UnitLoot"):
            result |= {d.item for group in loot.groups for d in group.definitions if d.isactive}
        for quest in cls.load("quests", "Quests"):
            result |= {r.itemid for r in list(quest.rewarditems) + list(quest.rewarditemschoice)}
        return result

    def look(self, item, model):
        """What the display of the item changes on the model; parts the model lacks change nothing."""
        parts, shown, layers = self.parts[model], {}, set()
        for variant in self.displays[item.displayid].variants:
            if variant.model not in (0, model):
                continue
            for name in variant.shown_by_name:
                if name in parts:
                    shown[name] = variant.material_overrides.get(name, "")
            layers |= {(l.sub_entity, l.layer, l.material) for l in variant.material_layers if l.sub_entity in parts}
        return tuple(sorted(shown.items())), tuple(sorted(layers))

    def test_every_piece_is_visible_on_every_player_model(self):
        for item in self.armor:
            for model in PLAYER_MESHES:
                with self.subTest(item=item.name, model=model):
                    self.assertNotEqual(self.look(item, model), ((), ()))

    def test_every_material_exists(self):
        for item in self.armor:
            for variant in self.displays[item.displayid].variants:
                for material in [*variant.material_overrides.values(), *(l.material for l in variant.material_layers)]:
                    with self.subTest(item=item.name, material=material):
                        self.assertTrue((CLIENT_ROOT / material).is_file())

    def test_no_two_pieces_look_the_same(self):
        for model in PLAYER_MESHES:
            looks = {}
            for item in self.armor:
                with self.subTest(item=item.name, model=model):
                    look = (item.inventorytype, self.look(item, model))
                    self.assertNotIn(look, looks, f"looks like {looks.get(look)}")
                    looks[look] = item.name

    def test_each_armor_type_covers_every_slot(self):
        levels = defaultdict(list)
        for item in self.armor:
            levels[item.subclass, item.inventorytype].append(item.requiredlevel)
        for armor_type in (CLOTH, LEATHER, MAIL):
            for slot in BODY_SLOTS:
                with self.subTest(armor_type=armor_type, slot=slot):
                    self.assertTrue(any(level <= 6 for level in levels[armor_type, slot]), "nothing up to level 6")
                    self.assertTrue(any(level >= 7 for level in levels[armor_type, slot]), "nothing from level 7")

    def test_trousers_reach_into_every_boot(self):
        for item in self.armor:
            for variant in self.displays[item.displayid].variants:
                legs = {l.sub_entity for l in variant.material_layers if l.layer == "Legs"}
                if legs:
                    with self.subTest(item=item.name):
                        self.assertLessEqual({"Boots_Peasant_02", "Boots_Battlemage_02", "Boots_Sentinel_02"}, legs)

    def test_a_close_top_leaves_no_hole_at_the_neck(self):
        """Hiding the body for a robe or hauberk takes the neckline with it, so its own skin piece must come back."""
        for display in self.displays.values():
            for variant in display.variants:
                if CLOSE_TOPS & set(variant.shown_by_name):
                    with self.subTest(display=display.id, model=variant.model):
                        self.assertEqual(len(SKIN_OF_TOPS & set(variant.shown_by_name)), 1)
                        self.assertIn("Naked_Body", variant.hidden_by_name)

    def test_a_close_top_hides_the_shirt(self):
        """A shirt lies further out than these tops and would show through them."""
        for display in self.displays.values():
            for variant in display.variants:
                if CLOSE_TOPS & set(variant.shown_by_name):
                    with self.subTest(display=display.id, model=variant.model):
                        self.assertLessEqual(SHIRT_PARTS, set(variant.hidden_by_name))

    def test_the_skin_of_a_close_top_has_the_tone_of_the_player(self):
        for avatar in AVATARS:
            data = (CLIENT_ROOT / f"Models/Character/{avatar}.char").read_bytes()
            entries = {name: data.count(bytes([len(name)]) + name.encode()) for name in (*SKIN_OF_TOPS, "Chest_Haven_Skin")}
            for name in SKIN_OF_TOPS:
                with self.subTest(avatar=avatar, part=name):
                    self.assertEqual(entries[name], entries["Chest_Haven_Skin"])

    def test_boots_of_their_own_keep_the_calf(self):
        """These boots end below or around the calf, which is a part of its own and carries the trousers."""
        for display in self.displays.values():
            for variant in display.variants:
                if {"Garb_BootHigh", "Garb_BootShort"} & set(variant.shown_by_name):
                    with self.subTest(display=display.id):
                        self.assertIn("Naked_Feet", variant.hidden_by_name)
                        self.assertNotIn("Naked_Boots", variant.hidden_by_name)

    def test_client_and_server_share_the_displays(self):
        self.assertEqual((EDITOR_DATA / "item_displays.data").read_bytes(),
                         (CLIENT_ROOT / "ClientDB/item_displays.data").read_bytes())

    def test_belts_replace_the_belt_of_the_top(self):
        """A worn belt must not overlap the belt that belongs to a shirt or chest."""
        for name in BELTS_OF_TOPS:
            for model, parts in self.parts.items():
                self.assertIn(name, parts, f"player model {model} lacks {name}")
        for item in self.items.values():
            if item.inventorytype != WAIST or item.displayid not in self.displays:
                continue
            for variant in self.displays[item.displayid].variants:
                handled = set(variant.hidden_by_name) | set(variant.shown_by_name)
                self.assertLessEqual(BELTS_OF_TOPS, handled,
                                     f"{item.name} (display {item.displayid}) leaves the belt of the top visible")

    def test_no_piece_makes_another_slot_invisible(self):
        """Shoulder mantles, for instance, have to stay visible over every robe and hauberk."""
        slot = lambda item: CHEST if item.inventorytype == ROBE else item.inventorytype
        for model in PLAYER_MESHES:
            hidden = {item.id: {name for variant in self.displays[item.displayid].variants
                                if variant.model in (0, model) for name in variant.hidden_by_name}
                      for item in self.armor}
            for item in self.armor:
                shown, layers = self.look(item, model)
                names = {name for name, _ in shown}
                if layers or not names:
                    continue
                culprits = [other.name for other in self.armor
                            if slot(other) != slot(item) and names <= hidden[other.id]]
                with self.subTest(item=item.name, model=model):
                    self.assertEqual(culprits, [])

    def test_a_hood_covers_the_forehead(self):
        """Hoods hide the hair, so a rim that sits too high shows a bald head."""
        heights = np.array([0.032, 0.045, 0.06, 0.08])
        for model, meshes in self.meshes.items():
            eyes = meshes["Eyes_01"].positions[:, 1].max()
            points = np.array([(x, eyes + h, 1.0) for x in (-0.03, 0.0, 0.03) for h in heights])
            forward = np.tile([0.0, 0.0, -1.0], (len(points), 1))
            head = meshes["Face_01"] if "Face_01" in meshes else meshes["SK_Hu_F_Head12"]
            skin = cast(points, forward, head.positions.astype(float), head.indices.reshape(-1, 3))[0]
            for name in HOODS:
                with self.subTest(model=model, hood=name):
                    hood = meshes[name]
                    cloth = cast(points, forward, hood.positions.astype(float), hood.indices.reshape(-1, 3))[0]
                    self.assertTrue((cloth < skin).all(), f"skin above the brows at {points[cloth >= skin].tolist()}")

    def test_a_hood_lies_over_every_robe(self):
        """The shoulder cape goes over collars and shoulder capes of robes instead of cutting through them."""
        for model, meshes in self.meshes.items():
            mantle = meshes["Garb_Mantle"].positions
            low, high = mantle.min(axis=0), mantle.max(axis=0)
            chest = np.array([0.0, high[1] - 0.17, (low[2] + high[2]) / 2])
            worn = [meshes[part].positions.astype(float) for part in UNDER_HOODS]
            names = np.repeat(UNDER_HOODS, [len(p) for p in worn])
            points = np.concatenate(worn)
            above = points[:, 1] > chest[1] + 0.02
            points, names = points[above], names[above]
            single = np.unique((points / 0.012).round(), axis=0, return_index=True)[1]
            points, names = points[single], names[single]
            reach = np.linalg.norm(points - chest, axis=1)
            for name in HOODS:
                with self.subTest(model=model, hood=name):
                    hood = meshes[name]
                    cloth = cast(np.tile(chest, (len(points), 1)), (points - chest) / reach[:, None],
                                 hood.positions.astype(float), hood.indices.reshape(-1, 3))[1]
                    through = np.isfinite(cloth) & (reach > cloth + 0.002)
                    self.assertEqual(sorted(set(names[through])), [], f"at {points[through].round(3).tolist()[:5]}")

    def test_everyone_with_the_shared_hood_names_its_cloth(self):
        """The hood of the bandits has pictures of its own; the material in the mesh belongs to the other parts."""
        for display in self.displays.values():
            for variant in display.variants:
                if "Bandit_Hood" in variant.shown_by_name:
                    with self.subTest(display=display.id, model=variant.model):
                        self.assertIn("/Armory/Hood_", variant.material_overrides.get("Bandit_Hood", ""))

    def test_nobody_wears_a_hood_through_a_neckerchief(self):
        """People put their displays on in order, so a hood after the shirt can take the scarf of the shirt away."""
        for person in self.models:
            worn = [self.displays[i] for i in person.item_displays if i in self.displays]
            for model in PLAYER_MESHES:
                visible = set()
                for variant in (v for d in worn for v in d.variants if v.model in (0, model)):
                    visible = (visible - set(variant.hidden_by_name)) | set(variant.shown_by_name)
                if visible & set(HOODS):
                    with self.subTest(person=person.name, model=model):
                        self.assertNotIn("Chest_Haven_Kerchief", visible)

    def test_nobody_wears_two_belts(self):
        """People get their looks from displays: a belt over a top that has a belt of its own must replace it."""
        belts = {name for parts in self.parts.values() for name in parts
                 if "Belt" in name or "Girdle" in name} - BELTS_OF_TOPS
        for person in self.models:
            worn = [self.displays[i] for i in person.item_displays if i in self.displays]
            for model in PLAYER_MESHES:
                variants = [(d.id, v) for d in worn for v in d.variants if v.model in (0, model)]
                for top, variant in variants:
                    own = BELTS_OF_TOPS & set(variant.shown_by_name)
                    for belt, other in variants:
                        if own and belt != top and belts & set(other.shown_by_name):
                            with self.subTest(person=person.name, model=model, top=top, belt=belt):
                                self.assertLessEqual(own, set(other.hidden_by_name) | set(other.shown_by_name))


if __name__ == "__main__":
    unittest.main()

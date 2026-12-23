# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards how shields sit on the playable character models.

The models differ in build and hair, so every shield display needs its own variant per model. A drawn
shield is strapped to the forearm: attached to lowerarm_l, parallel to the arm, facing away from it.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import math
import struct
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))
sys.path.insert(0, str(ROOT / "tools/world"))

EDITOR_DATA = ROOT / "data/editor/data"
CLIENT_ROOT = ROOT / "data/client"

SHIELD = 14
MALE_RIG = "Models/Character/Human/Male/HumanMale.skel"
FEMALE_RIG = "Models/Character/Human/Female/HumanFemale_V2.skel"
# Model data ids of the playable characters and the rig their mesh uses.
PLAYER_MODELS = {8: MALE_RIG, 7: FEMALE_RIG, 102: MALE_RIG, 101: FEMALE_RIG}


def rotate(bone, v):
    """Rotates v by the attachment's quaternion."""
    w, x, y, z = bone.rotation_w, bone.rotation_x, bone.rotation_y, bone.rotation_z
    tx, ty, tz = 2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])
    return (v[0] + w * tx + y * tz - z * ty, v[1] + w * ty + z * tx - x * tz, v[2] + w * tz + x * ty - y * tx)


def dot(a, b):
    return sum(i * j for i, j in zip(a, b))


def forearm(rig):
    """The vector from the elbow to the wrist, in the space of lowerarm_l."""
    from worldkit.formats.chunks import iter_chunks

    path = CLIENT_ROOT / rig
    for magic, payload in iter_chunks(path.read_bytes(), str(path)):
        payload = bytes(payload)
        if magic == b"ENOB" and payload[1:1 + payload[0]] == b"hand_l":
            return struct.unpack_from("<3f", payload, 1 + payload[0] + 2)
    raise AssertionError(f"{rig} has no hand_l")


class ShieldFitTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import load_modules
            load_modules(ROOT)
            items = importlib.import_module("items_pb2").Items()
            items.ParseFromString((EDITOR_DATA / "items.data").read_bytes())
            displays = importlib.import_module("item_display_pb2").ItemDisplayData()
            displays.ParseFromString((EDITOR_DATA / "item_displays.data").read_bytes())
            cls.forearms = {model: forearm(rig) for model, rig in PLAYER_MODELS.items()}
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")

        used = {item.displayid for item in items.entry if item.inventorytype == SHIELD}
        cls.shields = [entry for entry in displays.entry if entry.id in used and any(v.mesh for v in entry.variants)]

    def each_fit(self):
        for display in self.shields:
            for model in PLAYER_MODELS:
                with self.subTest(display=display.name, model=model):
                    variants = [v for v in display.variants if v.mesh and v.model in (0, model)]
                    self.assertEqual([v.model for v in variants], [model], "needs exactly one variant of its own")
                    yield model, variants[0]

    def test_there_are_shields(self):
        self.assertTrue(self.shields)

    def test_drawn_shield_is_strapped_to_the_forearm(self):
        for model, variant in self.each_fit():
            bone = variant.attached_bone_drawn
            self.assertEqual(bone.bone_name, "lowerarm_l")
            arm = self.forearms[model]
            length = math.sqrt(dot(arm, arm))
            axis = [c / length for c in arm]
            # Shield meshes face -X and have their top at +Y.
            self.assertLess(abs(dot(rotate(bone, (-1, 0, 0)), axis)), 0.1, "not parallel to the forearm")
            self.assertGreater(-dot(rotate(bone, (0, 1, 0)), axis), 0.99, "its top has to point to the elbow")

    def test_sheathed_shield_hangs_on_the_back(self):
        for _, variant in self.each_fit():
            self.assertEqual(variant.attached_bone_sheath.bone_name, "Back_M")
            self.assertEqual(variant.attached_bone_default, variant.attached_bone_sheath)

    def test_client_has_the_same_displays(self):
        self.assertEqual((EDITOR_DATA / "item_displays.data").read_bytes(),
                         (CLIENT_ROOT / "ClientDB/item_displays.data").read_bytes())


if __name__ == "__main__":
    unittest.main()

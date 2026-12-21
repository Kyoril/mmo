# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the materials of the Sentinel capes: Cape_Sentinel_01 is the cloth and uses the cape texture,
Cape_Sentinel_02 is the shoulder clasps and uses the armour set's texture. Swapped, the cloth shows
pieces of armour.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-item-designer/scripts"))

DISPLAYS = ROOT / "data/editor/data/item_displays.data"
MATERIAL_PREFIX = {"Cape_Sentinel_01": "Cape_", "Cape_Sentinel_02": "Set_"}


class CapeMaterialsTest(unittest.TestCase):
    def test_sentinel_cape_parts_use_their_own_texture(self):
        try:
            from proto_runtime import load_modules
            load_modules(ROOT)
            displays = importlib.import_module("item_display_pb2").ItemDisplayData()
            displays.ParseFromString(DISPLAYS.read_bytes())
        except (FileNotFoundError, OSError, SystemExit, ImportError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"data or protoc unavailable: {exc}")

        for display in displays.entry:
            for variant in display.variants:
                for part, prefix in MATERIAL_PREFIX.items():
                    if part in variant.material_overrides:
                        with self.subTest(display=display.name, model=variant.model, part=part):
                            material = variant.material_overrides[part].rsplit("/", 1)[-1]
                            self.assertTrue(material.startswith(prefix), material)


if __name__ == "__main__":
    unittest.main()

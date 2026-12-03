# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the daylight ambient of environment profile 1 "Falwyn Forest" (2026-12-03), the profile of the
start zone and the default of map 0:

* By day the ambient is bright enough that shade under the forest canopy stays readable. It used to be
  two thirds of Briarwatch Valley's and the shade came out nearly black at noon.
* The night keys keep their old values, so the night is as dark as before.
* The editor and the client copy of the catalog carry the same curve.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))

CATALOGS = (
    ROOT / "data/editor/data/environment_profiles.data",
    ROOT / "data/client/ClientDB/environment_profiles.data",
)
FALWYN_FOREST = 1
NOON_GREEN_MIN = 0.075
# time -> (r, g, b) of the keys that light the night.
NIGHT_KEYS = {
    0.0: (0.026, 0.032, 0.05),
    0.103: (0.026, 0.032, 0.05),
    0.171: (0.028, 0.026, 0.03),
    0.88: (0.026, 0.032, 0.05),
    1.0: (0.026, 0.032, 0.05),
}


class FalwynAmbientDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import compile_proto_modules
            compile_proto_modules(ROOT)
            module = importlib.import_module("environment_profiles_pb2")
        except (FileNotFoundError, OSError, SystemExit) as exc:
            raise unittest.SkipTest(f"protoc unavailable: {exc}")
        if not all(path.is_file() for path in CATALOGS):
            raise unittest.SkipTest("data submodules are not checked out")

        cls.curves = []
        for path in CATALOGS:
            catalog = module.EnvironmentProfiles()
            catalog.ParseFromString(path.read_bytes())
            profile = next(p for p in catalog.entry if p.id == FALWYN_FOREST)
            cls.curves.append([(k.time, k.r, k.g, k.b) for k in profile.ambient.key])

    def test_noon_ambient_keeps_forest_shade_readable(self):
        for curve in self.curves:
            noon = min(curve, key=lambda key: abs(key[0] - 0.5))
            self.assertAlmostEqual(noon[0], 0.5, delta=0.01)
            self.assertGreaterEqual(noon[2], NOON_GREEN_MIN)

    def test_night_keys_are_unchanged(self):
        for curve in self.curves:
            for time, expected in NIGHT_KEYS.items():
                key = min(curve, key=lambda k: abs(k[0] - time))
                self.assertAlmostEqual(key[0], time, delta=0.002)
                for actual, wanted in zip(key[1:], expected):
                    self.assertAlmostEqual(actual, wanted, delta=0.001)

    def test_editor_and_client_catalog_agree(self):
        self.assertEqual(self.curves[0], self.curves[1])


if __name__ == "__main__":
    unittest.main()

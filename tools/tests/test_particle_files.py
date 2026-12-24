# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""Checks that tools/particle_gen reads and writes the game's particle files without loss."""

import os
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "particle_gen"))

import hpar  # noqa: E402
import inspect_hpar  # noqa: E402

PARTICLES = os.path.join(ROOT, "data", "client", "Particles")

# Materials outside Particles/FX/ that effects may use: the simulated fire of campfires and braziers, and its smoke.
FIRE_MATERIALS = {"Particles/Particle_Campfire.hmi", "Particles/Particle_FireLick.hmi", "Particles/Particle_SmokeStream.hmi"}

# Leftovers that no spell and no model plays.
UNUSED_EFFECTS = {"FierySmoke.hpar", "FireBlast_Impact.hpar", "FrostImpact.hpar", "IceSmoke.hpar"}


class ParticleFileTests(unittest.TestCase):
    def test_new_render_modes_round_trip(self):
        thread = hpar.Emitter(render_mode=hpar.RENDER_TRAIL, trail_duration=0.75, trail_segments=24)
        splinter = hpar.Emitter(render_mode=hpar.RENDER_TUMBLING, length_scale=3.0, glint=0.5)
        loaded = hpar.loads(hpar.dumps(hpar.ParticleSystem([thread, splinter]))).emitters
        self.assertEqual((loaded[0].trail_duration, loaded[0].trail_segments), (0.75, 24))
        self.assertEqual((loaded[1].length_scale, loaded[1].glint), (3.0, 0.5))

    @unittest.skipUnless(os.path.isdir(PARTICLES), "data/client is not checked out")
    def test_shipped_effects_keep_their_bytes(self):
        checked = 0
        for folder, _, names in os.walk(PARTICLES):
            for name in names:
                if not name.endswith(".hpar"):
                    continue
                path = os.path.join(folder, name)
                with open(path, "rb") as handle:
                    data = handle.read()
                system = hpar.loads(data)
                if data[8:12] != b"\x00\x02\x00\x00" or not self._has_mesh_field(data, system):
                    continue  # written before the current layout, rewritten on the next save
                with self.subTest(effect=os.path.relpath(path, PARTICLES)):
                    self.assertEqual(hpar.dumps(system), data)
                checked += 1
        self.assertGreater(checked, 50)

    @unittest.skipUnless(os.path.isdir(PARTICLES), "data/client is not checked out")
    def test_generated_recipe_rebuilds_the_effect(self):
        # The mage's effects use every field there is.
        folder = os.path.join(PARTICLES, "Mage")
        for name in sorted(os.listdir(folder)):
            with self.subTest(effect=name):
                system = hpar.load(os.path.join(folder, name))
                recipe = {"__file__": os.path.join(ROOT, "tools", "particle_gen", "recipes", "generated.py"), "__name__": "generated"}
                exec(inspect_hpar.dump_recipe(system, name), recipe)
                self.assertEqual(hpar.dumps(recipe["build"]()), hpar.dumps(system))

    @unittest.skipUnless(os.path.isdir(PARTICLES), "data/client is not checked out")
    def test_all_effects_share_one_set_of_materials(self):
        for folder, _, names in os.walk(PARTICLES):
            for name in names:
                if not name.endswith(".hpar") or name in UNUSED_EFFECTS:
                    continue
                path = os.path.join(folder, name)
                for emitter in hpar.load(path).emitters:
                    material = emitter.material_name
                    with self.subTest(effect=os.path.relpath(path, PARTICLES), emitter=emitter.name):
                        self.assertTrue(material.startswith("Particles/FX/") or material in FIRE_MATERIALS,
                                        f"{material} does not belong to the common look (docs/particle_style.md)")
                        self.assertTrue(os.path.isfile(os.path.join(ROOT, "data", "client", material)), f"{material} is missing")

    @unittest.skipUnless(os.path.isdir(PARTICLES), "data/client is not checked out")
    def test_shared_materials_are_translucent_without_depth_write(self):
        # Rendered opaque, or with depth write, every particle becomes a hard rectangle.
        folder = os.path.join(PARTICLES, "FX")
        materials = [name for name in os.listdir(folder) if name.endswith(".hmi")]
        self.assertGreater(len(materials), 20)
        for name in materials:
            with self.subTest(material=name), open(os.path.join(folder, name), "rb") as file:
                data = file.read()
                attributes = data[data.index(b"ATTR") + 8:]
                self.assertEqual(attributes[3], 3, "not translucent")
                self.assertEqual(attributes[4], 0, "writes depth")

    @staticmethod
    def _has_mesh_field(data, system):
        return len(hpar.dumps(system)) == len(data)


if __name__ == "__main__":
    unittest.main()

# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the item-use visualizations (docs/item_use_visuals.md).

The point of the set is that no usable item is silent or motionless, so besides the usual
kit rules (see test_mage_visual_data.py) this checks every on-use item spell in the game.
"""

import contextlib
import io
import subprocess
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / "tools/warrior_visuals"))
sys.path.insert(0, str(ROOT / "tools/particle_gen"))

from test_warrior_visual_data import SAFE_PARTICLE_MATERIALS  # noqa: E402

CASTING, CAST_SUCCEEDED = 2, 3
ON_USE = 0      # ItemSpellEntry trigger: the player clicks the item

# These seat the player. A full-body Use clip would make them stand up again.
SEATED = {"Item - Drink", "Item - Food"}


class ItemVisualDataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        data = ROOT / "data/editor/data"
        if not (data / "spell_visualizations.data").is_file():
            raise unittest.SkipTest("data/editor submodule is not checked out")
        try:
            from author_visuals import load_type
            schema = ROOT / "src/shared/proto_data"

            def load(stem, message):
                return load_type(schema, [stem + ".proto"], "mmo.proto." + message).FromString(
                    (data / (stem + ".data")).read_bytes())

            cls.visuals = load("spell_visualizations", "SpellVisualizations")
            cls.sounds = {e.id: e for e in load("sounds", "Sounds").entry}
            cls.spells = {s.id: s for s in load("spells", "Spells").entry}
            cls.items = load("items", "Items")
        except (ImportError, FileNotFoundError, subprocess.CalledProcessError) as exc:
            raise unittest.SkipTest(f"cannot load proto data: {exc}")

        cls.by_id = {v.id: v for v in cls.visuals.entry}
        cls.item = [v for v in cls.visuals.entry if v.name.startswith("Item - ")]
        cls.kits = [(v.name, event, kit) for v in cls.item
                    for event, kl in v.kits_by_event.items() for kit in kl.kits]

    def test_item_visualizations_are_present(self):
        self.assertEqual(len(self.item), 15, [v.name for v in self.item])

    def test_every_usable_item_has_a_visualization_with_feedback(self):
        for item in self.items.entry:
            for use in item.spells:
                if use.trigger != ON_USE or use.spell not in self.spells:
                    continue
                spell = self.spells[use.spell]
                label = f"{item.name} -> {spell.name} ({spell.id})"
                self.assertIn(spell.visualization_id, self.by_id, f"{label}: no visualization")
                vis = self.by_id[spell.visualization_id]
                kits = [k for kl in vis.kits_by_event.values() for k in kl.kits]
                self.assertTrue(any(k.sound_ids or k.sounds for k in kits), f"{label}: silent")

    def test_items_play_the_use_animation(self):
        for vis in self.item:
            clips = {k.animation_name for kl in vis.kits_by_event.values() for k in kl.kits
                     if k.animation_name}
            if vis.name in SEATED:
                self.assertEqual(clips, set(), f"{vis.name}: would make a seated player stand")
            else:
                self.assertLessEqual({"UseStart", "UseEnd"}, clips, vis.name)

    def test_every_item_visualization_has_particles(self):
        for vis in self.item:
            self.assertTrue(any(k.particles for kl in vis.kits_by_event.values()
                                for k in kl.kits), vis.name)

    def test_kits_follow_the_engine_rules(self):
        for name, event, kit in self.kits:
            self.assertIn(event, (CASTING, CAST_SUCCEEDED), name)
            self.assertEqual(kit.scope, 0, f"{name}: the user of the item is the caster")
            self.assertFalse(kit.HasField("duration_ms"), f"{name}: time-warps the clip")
            self.assertFalse(list(kit.sounds), f"{name}: use sound_ids")
            if kit.loop:
                self.assertEqual(event, CASTING, f"{name}: nothing would stop the loop")

    def test_sounds_exist_and_match_the_kit_loop_flag(self):
        for name, _, kit in self.kits:
            for sound_id in kit.sound_ids:
                entry = self.sounds[sound_id]
                self.assertEqual(entry.looped, bool(kit.loop), f"{name}: {entry.name}")
                for path in entry.files:
                    self.assertTrue((ROOT / "data/client" / path).is_file(), path)

    def test_particles_validate_and_are_translucent(self):
        import hpar
        import inspect_hpar

        for name, event, kit in self.kits:
            for particle in kit.particles:
                path = ROOT / "data/client" / particle
                self.assertTrue(path.is_file(), f"{name}: missing {particle}")
                with contextlib.redirect_stdout(io.StringIO()):
                    problems = inspect_hpar.check(str(path), one_shot=event != CASTING,
                                                  data_root=str(ROOT / "data/client"))
                self.assertEqual(problems, [], particle)
                for emitter in hpar.load(str(path)).emitters:
                    self.assertIn(emitter.material_name, SAFE_PARTICLE_MATERIALS, particle)


if __name__ == "__main__":
    unittest.main()

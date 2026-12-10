# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the warrior visualization data invariants.

These are the mistakes the first warrior pass shipped: particle files that did not exist,
kits that time-warped their animation via duration_ms, and effects pointing at materials
the engine renders opaque. Skips rather than fails when protoc or the data submodules are
unavailable, so a partial checkout does not break the gate.
"""

import contextlib
import io
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# Instances the engine actually renders translucent. Particles/Additive.hmat above all is
# typed Unlit, which the engine renders opaque -- that single mistake turned every particle
# in the original warrior pass into a hard occluding rectangle.
SAFE_PARTICLE_MATERIALS = {
    "Particles/Particle_Beam.hmi",
    "Particles/Particle_Glow.hmi",
    "Particles/Particle_Ring.hmi",
    "Particles/Particle_Star.hmi",
    # The Spear path's sweep arc, gust smoke, torn leaves and Momentum wisps
    # (make_sprites.py instances: translucent, depth-write off).
    "Particles/Particle_Sweep.hmi",
    "Particles/Particle_Smoke.hmi",
    "Particles/Particle_Feather.hmi",
    "Particles/Particle_Wisp.hmi",
    # The item-use effects' flying points with their tail, the glare behind their flash and
    # the recall circle.
    "Particles/Particle_Comet.hmi",
    "Particles/Particle_Rays.hmi",
    "Particles/Particle_Sigil.hmi",
}

# Catalog ids of the Spear path sounds (tools/sfx_gen/recipes/spear.py).
SPEAR_SOUNDS = {
    "Warrior - Spear Whirl": 454,
    "Warrior - Impale": 455,
    "Warrior - Spear Storm": 456,
    "Warrior - Momentum": 457,
}

AURA_IDLE = 8
AURA_EVENTS = {5, 7, 8}   # AURA_APPLIED, AURA_TICK, AURA_IDLE

# The Spear path's visualizations and the particles each must reference (Task 13).
SPEAR_VISUALS = {
    "Warrior - Spear Whirl": (158, {"Particles/Warrior/SpearWhirl.hpar"}),
    "Warrior - Impale": (159, {"Particles/Warrior/ImpaleThrust.hpar",
                               "Particles/Warrior/ImpaleImpact.hpar"}),
    "Warrior - Spear Storm": (160, {"Particles/Warrior/SpearStorm.hpar"}),
    "Warrior - Momentum": (161, {"Particles/Warrior/MomentumProc.hpar",
                                 "Particles/Warrior/MomentumAura.hpar"}),
    # Marrowpiercer's equip proc (spell 1157) reuses Impale's impact.
    "Warrior - Marrowpiercer Surging Thrust": (162, {"Particles/Warrior/ImpaleImpact.hpar"}),
}


def _load():
    from google.protobuf import descriptor_pb2, descriptor_pool, message_factory
    sys.path.insert(0, str(ROOT / ".agents/skills/mmo-spell-designer/scripts"))
    from proto_runtime import find_protoc

    schema = ROOT / "src/shared/proto_data"
    with tempfile.TemporaryDirectory() as tmp:
        desc = Path(tmp) / "d.pb"
        subprocess.run([str(find_protoc(ROOT)), f"-I{schema}",
                        f"--descriptor_set_out={desc}", "--include_imports",
                        "spell_visualizations.proto", "sounds.proto"],
                       cwd=schema, check=True)
        file_set = descriptor_pb2.FileDescriptorSet.FromString(desc.read_bytes())

    pool = descriptor_pool.DescriptorPool()
    for f in file_set.file:
        pool.Add(f)

    visuals_type = message_factory.GetMessageClass(
        pool.FindMessageTypeByName("mmo.proto.SpellVisualizations"))
    sounds_type = message_factory.GetMessageClass(
        pool.FindMessageTypeByName("mmo.proto.Sounds"))

    visuals = visuals_type.FromString(
        (ROOT / "data/editor/data/spell_visualizations.data").read_bytes())
    sounds = sounds_type.FromString(
        (ROOT / "data/editor/data/sounds.data").read_bytes())
    return visuals, sounds


class WarriorVisualDataTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not (ROOT / "data/editor/data/spell_visualizations.data").is_file():
            raise unittest.SkipTest("data/editor submodule is not checked out")
        try:
            cls.visuals, cls.sounds = _load()
        except (ImportError, FileNotFoundError, subprocess.CalledProcessError) as exc:
            # Missing protoc, missing protobuf, or an uninitialised submodule -- environment
            # problems the gate should skip past. A corrupt .data file must NOT land here:
            # this suite exists to catch exactly that, so it has to fail, not skip.
            raise unittest.SkipTest(f"cannot load proto data: {exc}")

        cls.event_kits = [(v.name, event, kit)
                          for v in cls.visuals.entry if v.name.startswith("Warrior - ")
                          for event, kl in v.kits_by_event.items() for kit in kl.kits]
        cls.kits = [(name, kit) for name, _, kit in cls.event_kits]

    def test_warrior_visualizations_are_present(self):
        names = {v.name for v in self.visuals.entry if v.name.startswith("Warrior - ")}
        self.assertEqual(len(names), 19, f"expected 19 warrior visualizations, got {names}")

    def test_spear_visualizations_reference_their_effects(self):
        by_name = {v.name: v for v in self.visuals.entry}
        for name, (vis_id, particles) in SPEAR_VISUALS.items():
            self.assertIn(name, by_name)
            vis = by_name[name]
            self.assertEqual(vis.id, vis_id, f"{name}: spells 1131-1138 point at id {vis_id}")
            used = {p for kl in vis.kits_by_event.values() for kit in kl.kits for p in kit.particles}
            self.assertEqual(used, particles, name)

    def test_spear_visualizations_play_their_sounds(self):
        # One catalog sound per ability, through sound_ids only, on the cast; Momentum's
        # sound is its proc whoosh, never the looping aura idle.
        by_name = {v.name: v for v in self.visuals.entry}
        sounds = {e.id: e for e in self.sounds.entry}
        for name, sound_id in SPEAR_SOUNDS.items():
            vis = by_name[name]
            used = [(event, sid) for event, kl in vis.kits_by_event.items()
                    for kit in kl.kits for sid in kit.sound_ids]
            self.assertEqual(used, [(3, sound_id)], f"{name}: expected sound {sound_id} on the cast")
            self.assertFalse([kit for kl in vis.kits_by_event.values() for kit in kl.kits if kit.sounds],
                             f"{name}: raw sound paths")
            entry = sounds[sound_id]
            self.assertEqual(entry.name, name)
            self.assertFalse(entry.looped, f"{name}: ability sounds do not loop")
            for path in entry.files:
                self.assertTrue((ROOT / "data/client" / path).is_file(), f"{name}: missing {path}")

    def test_aura_kits_are_target_scoped_and_silent(self):
        # AURA_APPLIED re-fires on every stack refresh, and an aura kit's sound would play
        # each time; the effect belongs on the aura's holder, not on the caster.
        for name, event, kit in self.event_kits:
            if event in AURA_EVENTS:
                self.assertEqual(kit.scope, 1, f"{name}: aura kits must be TARGET-scoped")
                self.assertFalse(list(kit.sound_ids), f"{name}: aura kits carry no sound")

    def test_no_kit_time_warps_its_animation(self):
        # duration_ms becomes playRate = clipLength / duration. Guessed values ran the
        # original warrior animations 1.4x to 1.8x too fast.
        for name, kit in self.kits:
            self.assertFalse(kit.HasField("duration_ms"),
                             f"{name}: duration_ms time-warps the clip")

    def test_kits_use_the_sound_catalog_not_raw_paths(self):
        for name, kit in self.kits:
            self.assertFalse(list(kit.sounds),
                             f"{name}: warrior kits reference sound_ids, not file paths")

    def test_no_kit_sets_both_sound_fields(self):
        for name, kit in self.kits:
            self.assertFalse(kit.sounds and kit.sound_ids,
                             f"{name}: setting both fields double-triggers audio")

    def test_every_referenced_sound_id_exists(self):
        known = {e.id for e in self.sounds.entry}
        for name, kit in self.kits:
            for sound_id in kit.sound_ids:
                self.assertIn(sound_id, known, f"{name}: unknown sound id {sound_id}")

    def test_every_referenced_sound_file_exists(self):
        by_id = {e.id: e for e in self.sounds.entry}
        for name, kit in self.kits:
            for sound_id in kit.sound_ids:
                for path in by_id[sound_id].files:
                    self.assertTrue((ROOT / "data/client" / path).is_file(),
                                    f"{name}: missing sound file {path}")

    def test_every_referenced_particle_exists(self):
        for name, kit in self.kits:
            for particle in kit.particles:
                self.assertTrue((ROOT / "data/client" / particle).is_file(),
                                f"{name}: missing particle {particle}")

    def test_no_kit_loops(self):
        for name, kit in self.kits:
            self.assertFalse(kit.loop, f"{name}: a looping kit never self-terminates")

    def test_particle_files_pass_the_hpar_validator(self):
        # "Hand-packed .hpar bytes bypassing the validator" was one of the four original
        # defects this branch exists to fix, and until now nothing automated ran the
        # validator -- inspect_hpar.check() -- against the shipped warrior effects at all.
        # It catches what a preview screenshot cannot: an emitter-level loop flag (distinct
        # from the kit's own loop flag checked above -- an emitter that loops never reports
        # finished and leaks its owning scene node), burst spawn demand that exceeds
        # max_particles, a colour curve that does not fade to alpha 0, and a material that
        # is missing, non-translucent, or has depth-write on.
        sys.path.insert(0, str(ROOT / "tools/particle_gen"))
        import inspect_hpar

        data_root = str(ROOT / "data/client")
        checked = set()
        for name, event, kit in self.event_kits:
            for particle in kit.particles:
                if particle in checked:
                    continue
                checked.add(particle)
                path = ROOT / "data/client" / particle
                # An AURA_IDLE effect loops on purpose until aura removal tears it down;
                # everything else is a one-shot that has to finish by itself.
                with contextlib.redirect_stdout(io.StringIO()):
                    problems = inspect_hpar.check(str(path), one_shot=event != AURA_IDLE,
                                                  data_root=data_root)
                self.assertEqual(problems, [],
                                 f"{name}: {particle} failed hpar validation: {problems}")

    def test_every_particle_uses_a_translucent_material(self):
        # Particles/Additive.hmat is typed Unlit, so the engine renders it opaque and every
        # particle becomes a hard occluding rectangle -- the mistake that broke all ten
        # original warrior effects. Every emitter in every particle a warrior kit references
        # must use one of the known-translucent material instances.
        sys.path.insert(0, str(ROOT / "tools/particle_gen"))
        import hpar

        for name, kit in self.kits:
            for particle in kit.particles:
                path = ROOT / "data/client" / particle
                system = hpar.load(str(path))
                for emitter in system.emitters:
                    self.assertIn(
                        emitter.material_name, SAFE_PARTICLE_MATERIALS,
                        f"{name}: emitter {emitter.name!r} in {particle} uses "
                        f"{emitter.material_name!r}, which is not a known-translucent "
                        f"particle material")


if __name__ == "__main__":
    unittest.main()

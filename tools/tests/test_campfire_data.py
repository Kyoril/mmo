# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the campfires: how they look and that they burn.

* Every campfire in the world is placed as the Campfire world model (mesh, flames and light), never
  as the bare mesh, which is dark.
* Every campfire has exactly one hazard area trigger on it and every campfire trigger has its fire.
  The two live in different files, so moving only one of them would leave a fire that does not burn
  or an invisible spot that does.
* Every hazard spell exists and the burn is environmental fire damage.
* ClientDB mirrors the editor's spells and area triggers.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import math
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))
sys.path.insert(0, str(ROOT / "tools/world"))

EDITOR = ROOT / "data/editor/data"
CLIENT = ROOT / "data/client"
ENTITIES = CLIENT / "Worlds/Development/Development/Entities"
CAMPFIRE_MODEL = "Models/FalwynPlains/Props/Camp/Campfire.hwmo"
CAMPFIRE_MESH = "Models/FalwynPlains/Props/Camp/SM_hc_CampFire_A.hmsh"
DEVELOPMENT_MAP = 0

ENVIRONMENTAL_DAMAGE = 7
DAMAGE_TYPE_FIRE = 3
FIRE_SCHOOL = 2


class CampfireDataTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        try:
            from proto_runtime import compile_proto_modules
            compile_proto_modules(ROOT)
        except (FileNotFoundError, OSError, SystemExit) as exc:
            raise unittest.SkipTest(f"protoc unavailable: {exc}")
        if not (EDITOR / "area_triggers.data").is_file() or not ENTITIES.is_dir():
            raise unittest.SkipTest("the data submodules are not checked out")

        from worldkit.formats.wobj import parse_wobj

        triggers = importlib.import_module("area_triggers_pb2").AreaTriggers()
        triggers.ParseFromString((EDITOR / "area_triggers.data").read_bytes())
        cls.hazards = [entry for entry in triggers.entry if entry.hazard_spell]

        spells = importlib.import_module("spells_pb2").Spells()
        spells.ParseFromString((EDITOR / "spells.data").read_bytes())
        cls.spells = {entry.id: entry for entry in spells.entry}

        needles = (CAMPFIRE_MODEL.encode(), CAMPFIRE_MESH.encode())
        placed = [parse_wobj(path) for path in ENTITIES.rglob("*.wobj")
                  if any(needle in path.read_bytes() for needle in needles)]
        cls.fires = [entity for entity in placed if entity.asset == CAMPFIRE_MODEL]
        cls.bare = [entity for entity in placed if entity.asset == CAMPFIRE_MESH]

    def test_no_campfire_is_placed_as_the_bare_mesh(self):
        self.assertEqual([entity.position for entity in self.bare], [])
        self.assertTrue(self.fires)

    def test_the_model_has_flames_and_a_flickering_light(self):
        from worldkit.formats.chunks import iter_chunks
        from worldkit.formats.hwmo import parse_hwmo

        path = CLIENT / CAMPFIRE_MODEL
        meshes = [ref.mesh for ref in parse_hwmo(path).mesh_refs if ref.visible]
        self.assertIn(CAMPFIRE_MESH, meshes)
        for effect in ("Particles/Campfire.hpar", "Particles/Campfire_Body.hpar"):
            self.assertIn(effect, meshes)
            self.assertTrue((CLIENT / effect).is_file())

        lights = next(bytes(payload) for magic, payload in iter_chunks(path.read_bytes(), str(path)) if magic == b"TLOM")
        self.assertEqual(int.from_bytes(lights[:4], "little"), 1)
        self.assertGreater(lights[4 + 2], 0, "the light should flicker")

    def test_every_campfire_burns_exactly_once(self):
        hazards = [entry for entry in self.hazards if entry.map == DEVELOPMENT_MAP]
        for fire in self.fires:
            with self.subTest(fire=fire.position):
                near = [entry for entry in hazards
                        if math.dist(fire.position, (entry.x, entry.y, entry.z)) < 0.5]
                self.assertEqual(len(near), 1)

    def test_every_campfire_trigger_has_its_fire(self):
        for entry in self.hazards:
            if not entry.name.startswith("Campfire"):
                continue
            with self.subTest(trigger=entry.name):
                self.assertTrue(any(math.dist(fire.position, (entry.x, entry.y, entry.z)) < 0.5 for fire in self.fires))
                # Larger than the flames, smaller than the place people sit at.
                self.assertTrue(0.6 <= entry.radius <= 1.3)

    def test_the_burn_is_a_share_of_the_victims_health(self):
        for entry in self.hazards:
            with self.subTest(trigger=entry.name):
                self.assertIn(entry.hazard_spell, self.spells)
        for spell_id in {entry.hazard_spell for entry in self.hazards if entry.name.startswith("Campfire")}:
            spell = self.spells[spell_id]
            self.assertEqual(spell.spellSchool, FIRE_SCHOOL)
            self.assertEqual([effect.type for effect in spell.effects], [ENVIRONMENTAL_DAMAGE])
            self.assertEqual(spell.effects[0].miscvaluea, DAMAGE_TYPE_FIRE)
            self.assertTrue(1 <= spell.effects[0].basepoints <= 10)
            self.assertEqual(spell.casttime, 0)

    def test_client_db_mirrors_the_editor(self):
        for name in ("spells.data", "area_triggers.data"):
            with self.subTest(file=name):
                self.assertEqual((EDITOR / name).read_bytes(), (CLIENT / "ClientDB" / name).read_bytes())


if __name__ == "__main__":
    unittest.main()

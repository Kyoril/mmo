# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
"""
Guards the zones inside buildings and what zones sound like by day and by night (docs/zone-audio.md).

* The innkeepers stand in the zone of their inn, and the folk in front of the door do not.
* Every sound a zone names exists, loops, has its files and fades, so nightfall is a crossfade.
* Zones with an ambience of their own have one for the night as well.

Skips rather than fails when protoc or the data submodules are unavailable.
"""

import importlib
import sys
import unittest
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / ".agents/skills/mmo-npc-designer/scripts"))
sys.path.insert(0, str(ROOT / "tools/world"))

EDITOR = ROOT / "data/editor/data"
CLIENT = ROOT / "data/client"
ENTITIES = CLIENT / "Worlds/Development/Development/Entities"
CHEST = np.array([0.0, 1.0, 0.0])   # where the client asks for the zone, above the feet

INNS = {"Oakenshire Inn", "Crossroads Inn", "Haven Inn"}
UNDERGROUND = {"Rock Cellar", "Old Cistern"}   # brook and dripping water sound the same at every hour
PEOPLE_INSIDE = {"Old Harbin": "Oakenshire Inn", "Malrik Duskwright": "Oakenshire Inn", "Marta Coldwell": "Crossroads Inn"}
PEOPLE_OUTSIDE = ("Road-Warden Petra Lowell", "Ysolde Marrow")


def load(module, message):
	data = getattr(importlib.import_module(module + "_pb2"), message)()
	data.ParseFromString((EDITOR / (module + ".data")).read_bytes())
	return data


class ZoneAudioDataTest(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		try:
			from proto_runtime import compile_proto_modules
			compile_proto_modules(ROOT)
		except (FileNotFoundError, OSError, SystemExit) as exc:
			raise unittest.SkipTest(f"protoc unavailable: {exc}")
		if not (EDITOR / "zones.data").is_file() or not ENTITIES.is_dir():
			raise unittest.SkipTest("the data submodules are not checked out")

		cls.zones = {zone.id: zone for zone in load("zones", "Zones").entry}
		cls.sounds = {sound.id: sound for sound in load("sounds", "Sounds").entry}
		names = {unit.id: unit.name for unit in load("units", "Units").entry}
		cls.people = {names.get(spawn.unitentry): np.array([spawn.positionx, spawn.positiony, spawn.positionz])
					  for entry in load("maps", "Maps").entry if entry.id == 0 for spawn in entry.unitspawns}
		cls.volumes = cls.placed_volumes()

	@classmethod
	def placed_volumes(cls):
		"""(zone, world to model matrix, box) of every volume of every area in the world."""
		from worldkit.formats.hwmo import parse_hwmo
		from worldkit.formats.wobj import parse_wobj
		from worldkit.geometry import trs_matrix

		models, found = {}, []

		def visit(path, matrix, placement_zone):
			if path not in models:
				models[path] = parse_hwmo(CLIENT / path) if (CLIENT / path).is_file() else None
			model = models[path]
			if model is None:
				return
			for area in model.areas:
				zone = area.zone or placement_zone
				if zone:
					found.extend((zone, np.linalg.inv(matrix), np.array(box)) for box in area.volumes)
			for child in model.children:
				visit(child.model, matrix @ trs_matrix(child.position, child.rotation, child.scale), placement_zone)

		for path in ENTITIES.rglob("*.wobj"):
			if b"OMWW" in path.read_bytes():
				entity = parse_wobj(path)
				visit(entity.asset, trs_matrix(entity.position, entity.rotation, entity.scale), entity.zone)
		return found

	def zone_at(self, feet):
		"""Name of the zone at this place, None in the open. The smallest volume wins, as in the client."""
		point = np.append(feet + CHEST, 1.0)
		around = []
		for zone, to_model, (low, high) in self.volumes:
			local = (to_model @ point)[:3]
			if (local >= low).all() and (local <= high).all():
				around.append((np.prod(high - low), self.zones[zone].name))
		return min(around)[1] if around else None

	def test_people_of_the_inns_are_in_the_zone_of_their_inn(self):
		for person, inn in PEOPLE_INSIDE.items():
			with self.subTest(person=person):
				self.assertEqual(self.zone_at(self.people[person]), inn)

	def test_the_zone_ends_at_the_walls(self):
		for person in PEOPLE_OUTSIDE:
			with self.subTest(person=person):
				self.assertNotIn(self.zone_at(self.people[person]), INNS)

	def test_every_inn_is_a_place_with_its_own_name_and_the_tavern_music(self):
		inns = [zone for zone in self.zones.values() if zone.name in INNS]
		self.assertEqual({zone.name for zone in inns}, INNS)
		self.assertLessEqual({zone.id for zone in inns}, {zone for zone, _, _ in self.volumes})
		for zone in inns:
			with self.subTest(inn=zone.name):
				self.assertEqual({entry.locale for entry in zone.name_loc if entry.value}, {1, 2, 3, 4})
				self.assertIn(zone.parentzone, self.zones)
				self.assertFalse(zone.inherit_parent_audio, "the birds and crickets stay outside")
				self.assertEqual(sorted(Path(file).name for file in self.sounds[zone.music_sound].files), ["Tavern Dance.mp3", "Tavern.mp3"])

	def test_zone_sounds_loop_and_fade(self):
		for zone in self.zones.values():
			for field, category in (("music_sound", 1), ("night_music_sound", 1), ("ambience_sound", 2), ("night_ambience_sound", 2)):
				sound_id = getattr(zone, field)
				if not sound_id:
					continue
				with self.subTest(zone=zone.name, field=field):
					sound = self.sounds[sound_id]
					self.assertEqual(sound.category, category)
					self.assertTrue(sound.looped)
					self.assertGreaterEqual(sound.fade_in_ms, 1000)
					self.assertGreaterEqual(sound.fade_out_ms, 1000)
					for file in sound.files:
						self.assertTrue((CLIENT / file).is_file(), file)

	def test_day_ambience_comes_with_a_night_ambience(self):
		for zone in self.zones.values():
			if zone.ambience_sound and zone.name not in UNDERGROUND:
				with self.subTest(zone=zone.name):
					self.assertNotIn(zone.night_ambience_sound, (0, zone.ambience_sound))

	def test_client_tables_mirror_the_editor(self):
		for name in ("zones.data", "sounds.data"):
			self.assertEqual((EDITOR / name).read_bytes(), (CLIENT / "ClientDB" / name).read_bytes(), name)


if __name__ == "__main__":
	unittest.main()

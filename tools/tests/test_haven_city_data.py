#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the quarters and squares of the new city of Haven: each is a place of its own below Haven, named in every
language, and stands on the map.

Their names come from the volumes of one world model. If its placement gets lost, the whole city is called Haven
again, without any error.

The paving of the city is a ground material of its own. Only the terrain pages use it, so a search for users among the
placed models misses it, and without the file the client only logs an error and shows bare earth.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_haven_city_data.py
"""

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data" / "client"
ENTITIES = CLIENT / "Worlds" / "Development" / "Development" / "Entities"
AREAS = "Models/Haven/Study/S2_Gebiete.hwmo"
TERRAIN = CLIENT / "Worlds" / "Development" / "Development" / "Terrain"
PAGES = ("30_33", "30_34", "30_35", "31_33", "31_34", "31_35")
PAVING = "Models/Haven/Study/S2_Stadtboden.hmi"
HAVEN = 3
PLACES = set(range(60, 78))
# The cellar and the cistern below the city are rooms of the tunnel, which names them itself.
UNDERGROUND = {78, 79}


def setUpModule():
	global ZONES
	try:
		from worldkit.data import load_game_data
		ZONES = {zone.id: zone for zone in load_game_data().zones.values()}
	except (FileNotFoundError, OSError, SystemExit) as exc:
		raise unittest.SkipTest(f"data or protoc unavailable: {exc}")


class HavenCityTest(unittest.TestCase):
	def test_places_are_named_in_every_language_and_belong_to_haven(self):
		languages = {text.locale for text in ZONES[HAVEN].name_loc}
		for zone_id in PLACES | UNDERGROUND:
			with self.subTest(zone=zone_id):
				zone = ZONES[zone_id]
				self.assertEqual(zone.parentzone, HAVEN)
				self.assertEqual({text.locale for text in zone.name_loc if text.value}, languages)

	def test_the_model_with_the_places_stands_in_the_world_once(self):
		from worldkit.formats.hwmo import parse_hwmo
		self.assertEqual({area.zone for area in parse_hwmo(CLIENT / AREAS).areas}, PLACES)
		name = AREAS.encode()
		self.assertEqual(sum(name in path.read_bytes() for path in ENTITIES.rglob("*.wobj")), 1)

	def test_the_ground_materials_of_the_city_exist(self):
		used = set()
		for page in PAGES:
			used |= {name.decode() for name in re.findall(rb"Models/[\w./ -]+?\.hmi", (TERRAIN / f"{page}.tile").read_bytes())}
		self.assertIn(PAVING, used)
		self.assertEqual([], sorted(name for name in used if not (CLIENT / name).is_file()))


if __name__ == "__main__":
	unittest.main()

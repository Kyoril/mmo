#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the quarters and squares of the new city of Haven: each is a place of its own below Haven, named in every
language, and stands on the map.

Their names come from the volumes of one world model. If its placement gets lost, the whole city is called Haven
again, without any error.

The paving of the city is a ground material of its own. Only the terrain pages use it, so a search for users among the
placed models misses it, and without the file the client only logs an error and shows bare earth.

The tunnel lies below the ground of the city, so the terrain has holes where its gates, stairs and halls are. Whoever
writes the terrain page anew closes them, and the ground then stands in the gates.

Skips rather than fails when protoc or the data submodules are unavailable.

	python tools/tests/test_haven_city_data.py
"""

import re
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

import numpy as np  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
CLIENT = ROOT / "data" / "client"
ENTITIES = CLIENT / "Worlds" / "Development" / "Development" / "Entities"
AREAS = "Models/Haven/Study/S2_Gebiete.hwmo"
TERRAIN = CLIENT / "Worlds" / "Development" / "Development" / "Terrain"
PAGES = ("30_33", "30_34", "30_35", "31_33", "31_34", "31_35")
PAVING = "Models/Haven/Study/S2_Stadtboden.hmi"
TUNNEL = "Models/Haven/Study/S2_Kg.hwmo"
# What a player needs above the floor.
HEADROOM = 2.0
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

	def test_no_ground_stands_in_the_tunnel(self):
		from worldkit.formats.hwmo import parse_hwmo
		from worldkit.formats.wobj import parse_wobj
		model = parse_hwmo(CLIENT / TUNNEL)
		placements = [parse_wobj(path) for path in ENTITIES.rglob("*.wobj") if TUNNEL.encode() in path.read_bytes()]
		self.assertEqual(len(placements), 1)
		self.assertEqual((placements[0].rotation, placements[0].scale), ((1, 0, 0, 0), (1, 1, 1)))
		offset = np.array(placements[0].position)

		floors = np.concatenate([floor_points(group) for group in model.groups if group.interior]) + offset
		self.assertGreater(len(floors), 1000)
		doors = []
		for group in (group for group in model.groups if group.interior):
			for portal, target in group.portal_links:
				if not model.groups[target].interior:
					corners = np.array(model.portals[portal])
					low, high = corners.min(axis=0), corners.max(axis=0)
					doors.append([low[0], low[1], low[2]] + np.linspace(0.1, 0.9, 9)[:, None] * [high[0] - low[0], 0, high[2] - low[2]] + offset)
		self.assertEqual(len(doors), 2)

		for name, points in (("gates", np.concatenate(doors)), ("floors", floors)):
			with self.subTest(where=name):
				blocked = points[ground_above(points)]
				self.assertEqual([], blocked[:5].round(1).tolist(), f"{len(blocked)} of {len(points)} places are filled with ground (world x, y, z)")


def floor_points(group):
	"""Points all over the floors of a room, in the space of its world model."""
	from test_haven_rooms_data import placed
	triangles, _ = placed(group.mesh_refs, np.zeros(3))
	normals = np.cross(triangles[:, 1] - triangles[:, 0], triangles[:, 2] - triangles[:, 0])
	area = np.linalg.norm(normals, axis=1)
	flat = triangles[(area > 0.2) & (normals[:, 1] > 0.7 * area)]
	points = np.concatenate([flat[:, 0] * a + flat[:, 1] * b + flat[:, 2] * (1 - a - b) for a, b in ((1 / 3, 1 / 3), (0.6, 0.2), (0.2, 0.6), (0.2, 0.2))])
	low, high = np.array([volume[0] for volume in group.volumes]), np.array([volume[1] for volume in group.volumes])
	return points[((points[:, None] + [0, 0.5, 0] >= low) & (points[:, None] + [0, 0.5, 0] <= high)).all(axis=2).any(axis=1)]


def ground_above(points):
	"""Which points have the surface of the ground between them and the head of a player who stands there."""
	from worldkit.constants import CELL_SIZE, page_of, page_origin
	from worldkit.formats.tile import parse_tile
	from worldkit.surface import sample_many
	blocked = np.zeros(len(points), bool)
	pages = np.array([page_of(x, z) for x, _, z in points])
	for page in np.unique(pages, axis=0):
		tile, here = parse_tile(TERRAIN / f"{page[0]}_{page[1]}.tile"), np.nonzero((pages == page).all(axis=1))[0]
		local = points[here][:, [0, 2]] - page_origin(*page)
		cells = np.clip((local / CELL_SIZE).astype(int), 0, 127)
		above = sample_many(tile.outer, tile.inner, local[:, 0], local[:, 1]) - points[here][:, 1]
		blocked[here] = ~tile.hole_cells()[cells[:, 1], cells[:, 0]] & (above > 0.1) & (above < HEADROOM)
	return blocked


if __name__ == "__main__":
	unittest.main()

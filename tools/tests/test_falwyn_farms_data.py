#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the farm fields west of Haven's river (docs/falwyn-farms.md).

The first fences there were pieces of broken fence set end to end: they had gaps, stepped at every joint
and stopped in mid-air. The fences now are posts and rails of their own, and every rail has to end inside
a post at both ends. The grain is placed foliage, so nothing keeps it from being planted over the things
that quests put into the fields: those have to stay in the open.

Skips rather than fails when the data submodules or protoc are unavailable.

	python tools/tests/test_falwyn_farms_data.py
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402

import numpy as np  # noqa: E402

from worldkit.data import load_game_data  # noqa: E402
from worldkit.formats.hfol import load_hfol  # noqa: E402
from worldkit.geometry import quat_to_matrix  # noqa: E402

CLIENT = Path(__file__).resolve().parents[2] / "data" / "client"
FOLIAGE = CLIENT / "Worlds" / "Development" / "Development" / "Foliage"
PAGES = (7712, 7713)
FARM = "Models/FalwynPlains/Farm/"
RAIL_LENGTH = 2.5
# Rails end in the middle of a post, which is about 0.2 m thick.
JOINT = 0.12
# Rails that lie on the ground (the broken pen of quest 82) are squeezed flat.
FALLEN = 0.5
# Half sizes of the patches of standing grain, a little less than they really are: ears may lean over something.
GRAIN = {"Field": (1.7, 1.7), "Strip": (1.7, 0.5), "Green": (1.7, 1.7), "Tuft": (0.5, 0.5)}


def farm_pieces():
	return [(i.mesh[len(FARM):-len(".hmsh")], i) for page in PAGES for i in load_hfol(FOLIAGE / f"{page}.hfol").instances
		if i.mesh.startswith(FARM)]


def grain_size(name):
	if not name.startswith("Wheat_") or "Edge" in name or "Flattened" in name:
		return None
	for part in ("Tuft", "Strip", "Field", "Green"):
		if part in name:
			return GRAIN[part]
	return None


@unittest.skipUnless(FOLIAGE.is_dir(), "data submodules not checked out")
class FalwynFarmsTests(unittest.TestCase):
	@classmethod
	def setUpClass(cls):
		cls.pieces = farm_pieces()

	def test_every_rail_ends_in_a_post(self):
		posts = np.array([i.position for name, i in self.pieces if name.startswith(("Fence_Post", "Gate_Post"))])
		rails = [i for name, i in self.pieces if name.startswith("Fence_Rails") and i.scale[1] > FALLEN]
		self.assertGreater(len(rails), 400)
		loose = []
		for rail in rails:
			start = np.array(rail.position)
			end = start + quat_to_matrix(np.array(rail.rotation)) @ np.array((RAIL_LENGTH * rail.scale[0], 0.0, 0.0))
			for point in (start, end):
				if np.linalg.norm(posts - point, axis=1).min() > JOINT:
					loose.append(tuple(round(float(v), 1) for v in point))
		self.assertEqual([], loose, "fence rails that end beside a post")

	def test_no_grain_on_quest_objects_and_creatures(self):
		try:
			data = load_game_data()
		except (FileNotFoundError, OSError, SystemExit) as exc:
			self.skipTest(f"protoc unavailable: {exc}")
		world = data.maps[0]
		spots = [(s.name, s.positionx, s.positionz) for s in world.unitspawns]
		spots += [(s.name, s.location.positionx, s.location.positionz) for s in world.objectspawns]
		covered = []
		for name, piece in self.pieces:
			size = grain_size(name)
			if size is None:
				continue
			turn = quat_to_matrix(np.array(piece.rotation))
			for spot, x, z in spots:
				dx, dz = x - piece.position[0], z - piece.position[2]
				if dx * dx + dz * dz > 9:
					continue
				u, v = turn[0, 0] * dx + turn[2, 0] * dz, turn[0, 2] * dx + turn[2, 2] * dz
				if abs(u) < size[0] and abs(v) < size[1]:
					covered.append((spot, name))
		self.assertEqual([], covered, "standing grain over a spawn point")


if __name__ == "__main__":
	unittest.main()

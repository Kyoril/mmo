#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""No fir of map 0 (Tree_05, SM_Tree_05) may stand with its trunk in the air.

The forests are scattered with the origin of the tree at the height of the ground or 0.2 m below it. On a steep slope
the ground falls away under the downhill side of the trunk, so the trunk has to reach far enough into the ground
(docs/foliage_system.md, "Trunks on Slopes"). If this fails after a change of the land, the trees there kept their old
heights: build the sector again, or keep the wood off a slope that steep.

	python tools/tests/test_tree_feet_data.py
"""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_fixtures  # noqa: F401,E402  (puts tools/world on sys.path)

import numpy as np  # noqa: E402

from worldkit.constants import page_origin  # noqa: E402
from worldkit.formats.hfol import load_hfol  # noqa: E402
from worldkit.formats.hmsh import parse_hmsh  # noqa: E402
from worldkit.formats.tile import parse_tile  # noqa: E402
from worldkit.surface import sample_many  # noqa: E402

CLIENT = Path(__file__).resolve().parents[2] / "data" / "client"
WORLD = CLIENT / "Worlds" / "Development" / "Development"
TREES = {"Models/FalwynPlains/Trees/Tree_05.hmsh": "Bark.hmat", "Models/Trees/SM_Tree_05.hmsh": "Tree_01_Branch.hmat"}	# model -> material of its trunk
LEVELS = ("", "_LOD1", "_LOD2", "_LOD3")
GAP = 0.05


def foot(mesh, bark):
	"""The lower end of the trunk: all vertices within 5 cm of the lowest one."""
	trunk = np.concatenate([part.positions for part in parse_hmsh(CLIENT / mesh).submeshes if part.material.endswith(bark)])
	return trunk[trunk[:, 1] < trunk[:, 1].min() + 0.05]


def placed(points, tree):
	w, *axis = tree.rotation
	points = points * np.array(tree.scale)
	turn = np.cross(axis, points)
	return points + 2 * (w * turn + np.cross(axis, turn)) + np.array(tree.position)


def ground(points):
	"""Heights of the terrain below world positions, which may lie on several pages."""
	heights, pages = np.zeros(len(points)), np.floor(points[:, [0, 2]] / page_origin(33, 33)[0]).astype(int) + 32
	for x, z in np.unique(pages, axis=0).tolist():
		here, (left, top) = (pages == (x, z)).all(axis=1), page_origin(x, z)
		tile = terrain(x, z)
		heights[here] = sample_many(tile.outer, tile.inner, points[here, 0] - left, points[here, 2] - top)
	return heights


def terrain(x, z, loaded={}):
	if (x, z) not in loaded:
		loaded[x, z] = parse_tile(WORLD / "Terrain" / f"{x}_{z}.tile")
	return loaded[x, z]


@world_fixtures.requires_live_data
class TreeFeetTests(unittest.TestCase):
	def test_no_trunk_ends_above_the_ground(self):
		feet, trees = {mesh: foot(mesh, bark) for mesh, bark in TREES.items()}, []
		for file in sorted((WORLD / "Foliage").glob("*.hfol")):
			if b"Tree_05.hmsh" in file.read_bytes():
				trees += [tree for tree in load_hfol(file).instances if tree.mesh in TREES]
		self.assertGreater(len(trees), 1000, "the trees have another name now")

		ends = [placed(feet[tree.mesh], tree) for tree in trees]
		air = np.concatenate(ends)
		air = air[:, 1] - ground(air)
		gaps = np.maximum.reduceat(air, np.cumsum([0] + [len(end) for end in ends[:-1]]))
		worst = [f"{gaps[i]:.2f} m below {trees[i].mesh.split('/')[-1]} at {np.round(trees[i].position, 1).tolist()}" for i in np.argsort(-gaps) if gaps[i] > GAP]
		self.assertEqual([], worst[:10], f"{len(worst)} trunks hang in the air")

	def test_the_trunk_ends_at_the_same_depth_all_round_and_at_every_distance(self):
		"""A single long root would satisfy the test above, and a shorter trunk of a simplified model would float far away."""
		for mesh, bark in TREES.items():
			depth = foot(mesh, bark)[:, 1].min()
			for level in LEVELS:
				with self.subTest(mesh=mesh, level=level):
					end = foot(mesh.replace(".hmsh", f"{level}.hmsh"), bark)
					self.assertAlmostEqual(depth, end[:, 1].min(), delta=0.05)
					around = np.sort(np.degrees(np.arctan2(end[:, 2], end[:, 0])))
					self.assertLess(np.diff(np.append(around, around[0] + 360)).max(), 100, "the trunk is open on one side")


if __name__ == "__main__":
	unittest.main()

#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""No tree of map 0 may stand with its trunk in the air.

The forests are scattered with the origin of the tree at the height of the ground or 0.2 m below it. On a steep slope
the ground falls away under the downhill side of the trunk, so the trunk has to reach far enough into the ground
(docs/foliage_system.md, "Trunks on Slopes"). If this fails after a change of the land, the trees there kept their old
heights: build the sector again, or keep the wood off a slope that steep. A new kind of tree gets a root of its own and
a line in TREES.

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
TREES = {	# models -> material of their trunk
	"FalwynPlains/Trees/Tree_0[35].hmsh": "Bark.hmat",
	"Trees/Tree_0[123].hmsh": "Tree_01_Branch.hmat",
	"Trees/SM_[Tt]ree_0[56].hmsh": "Tree_01_Branch.hmat",
	"FalwynRing/Urwald/Slim_*[0-9].hmsh": "Ring_Forest_SlimBark.hmi",
	"FalwynRing/Nordwald/Spruce_Old_0[123].hmsh": "Bark.hmat",
	"FalwynRing/Silberhain/Birch_[0GY]*[1-5].hmsh": "Ring_Silber_Foot.hmi",
	"FalwynRing/Windschatten/Pine_Wind_0[123].hmsh": "Ring_Bark_Pine.hmi",
	"Dreamscape/Trees/SM_Tree_[A-F]_0[123].hmsh": "TreeTrunk_01.hmi",
}
LEVELS = ("", "_LOD1", "_LOD2", "_LOD3")
GAP = 0.05
ISLANDS = (101, -1134, 50)	# x, z, radius of the floating islands in the tower lake: trees up there stand on rock, not on the terrain


def models():
	"""Every model of TREES with the material of its trunk."""
	found = {}
	for pattern, bark in TREES.items():
		files = [f for f in sorted((CLIENT / "Models").glob(pattern)) if "_LOD" not in f.name]
		assert files, f"no tree is called {pattern} any more"
		found.update({f.relative_to(CLIENT).as_posix(): bark for f in files})
	return found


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
		feet = {mesh: foot(mesh, bark) for mesh, bark in models().items()}
		trees = [tree for file in sorted((WORLD / "Foliage").glob("*.hfol")) for tree in load_hfol(file).instances if tree.mesh in feet]
		self.assertGreater(len(trees), 10000, "the trees have another name now")

		ends = [placed(feet[tree.mesh], tree) for tree in trees]
		air = np.concatenate(ends)
		air = air[:, 1] - ground(air)
		gaps = np.maximum.reduceat(air, np.cumsum([0] + [len(end) for end in ends[:-1]]))
		x, z, radius = ISLANDS
		gaps[[gap > 10 and np.hypot(tree.position[0] - x, tree.position[2] - z) < radius for gap, tree in zip(gaps, trees)]] = 0
		worst = [f"{gaps[i]:.2f} m below {trees[i].mesh.split('/')[-1]} at {np.round(trees[i].position, 1).tolist()}" for i in np.argsort(-gaps) if gaps[i] > GAP]
		self.assertEqual([], worst[:10], f"{len(worst)} trunks hang in the air")

	def test_the_whole_trunk_has_its_root_at_every_distance(self):
		"""One long root would satisfy the test above, and a simplified model without its root would float far away."""
		for mesh, bark in models().items():
			full = foot(mesh, bark)
			size = np.ptp(full, axis=0)[[0, 2]]
			for level in LEVELS:
				name = mesh.replace(".hmsh", f"{level}.hmsh")
				if level and not (CLIENT / name).is_file():
					continue
				with self.subTest(model=name):
					end = foot(name, bark)
					self.assertAlmostEqual(full[:, 1].min(), end[:, 1].min(), delta=0.05)
					self.assertTrue((np.ptp(end, axis=0)[[0, 2]] > 0.6 * size).all(), "a stem has lost its root")
					middle = (full.min(axis=0) + full.max(axis=0)) / 2
					around = np.sort(np.degrees(np.arctan2(end[:, 2] - middle[2], end[:, 0] - middle[0])))
					self.assertLess(np.diff(np.append(around, around[0] + 360)).max(), 180, "the trunk is open on one side")


if __name__ == "__main__":
	unittest.main()

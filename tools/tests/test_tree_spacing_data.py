#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the woods of the continent (map 0) against two trees standing in one trunk, and the graphs that grow them.

Several kinds of trees of a wood are drawn from the same candidate points, and each kind only thins out itself. Until
2026-12-31 a spruce and a slim tree could so win the same point: 2534 trees stood exactly inside another one.

The woods are grown again whenever a piece of land is rebuilt. A graph that no longer knows a kind of area leaves that
area empty, and nobody notices before the next rebuild: on 2026-12-31 the graph of the ring was overwritten with the
state of 2026-12-26, which knew none of the composed woods.

Skips rather than fails when the data submodules are unavailable.

	python tools/tests/test_tree_spacing_data.py
"""

import json
import math
import sys
import unittest
from collections import defaultdict
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from world_fixtures import requires_live_data  # noqa: E402

from test_tree_depth_data import CLIENT, WORLD, is_tree  # noqa: E402
from worldkit.formats.hfol import load_hfol  # noqa: E402

BIOMES = CLIENT / "Editor" / "Pcg" / "Biomes"

# The graphs keep one metre. An instance does not see the trees of the one next to it, so the seam gets a little less.
MIN_DISTANCE = 0.8


def is_upright(mesh):
	"""A bush may grow at the foot of a tree."""
	return "bush" not in mesh.lower() and "shrub" not in mesh.lower() and is_tree(mesh)


def close_pairs(places, distance):
	"""(distance, index, index) of all places (x, z) closer to each other than the distance."""
	cells = defaultdict(list)
	for k, (x, z) in enumerate(places):
		cells[int(x // distance), int(z // distance)].append(k)
	found = []
	for (column, row), inside in cells.items():
		around = [k for i in (-1, 0, 1) for j in (-1, 0, 1) for k in cells.get((column + i, row + j), ())]
		found += [(math.dist(places[a], places[b]), a, b) for a in inside for b in around if a < b and math.dist(places[a], places[b]) < distance]
	return sorted(found)


@requires_live_data
class TreeSpacingTest(unittest.TestCase):
	def test_close_pairs_are_found_across_cells(self):
		self.assertEqual([(a, b) for _, a, b in close_pairs([(0.0, 0.0), (-0.1, 0.1), (0.7, 0.7), (5.0, 5.0), (5.0, 5.0)], 0.8)], [(3, 4), (0, 1)])

	def test_no_two_trees_stand_in_one_trunk(self):
		trees = [(file.stem, plant) for file in sorted((WORLD / "Foliage").glob("*.hfol")) for plant in load_hfol(file).instances if is_upright(plant.mesh)]
		self.assertGreater(len(trees), 10000, "hardly any trees found, the test looks at the wrong plants")
		wrong = close_pairs([(plant.position[0], plant.position[2]) for _, plant in trees], MIN_DISTANCE)
		if wrong:
			name = lambda k: trees[k][1].mesh.split("/")[-1]
			first = [f"  page {'{}_{}'.format(*divmod(int(trees[a][0]), 256))}: {name(a)} and {name(b)} at {', '.join(f'{v:.1f}' for v in trees[a][1].position)}, {distance:.2f} m apart"
				for distance, a, b in wrong[:20]]
			self.fail(f"{len(wrong)} pairs of trees stand closer than {MIN_DISTANCE} m. Keep the kinds apart in the graph that grows them, then take one of "
				"the two out of the plant page and out of the record of its PCG instance (docs/falwyn-ring.md):\n" + "\n".join(first))

	def test_every_kind_of_area_is_known_to_a_graph(self):
		known = set()
		for file in BIOMES.glob("*/Graphs/*.hpcgg"):
			for node in json.loads(file.read_text(encoding="utf-8"))["nodes"]:
				if node["type"] == "GetControls":
					known.update(tag.strip() for tag in node["settings"].get("tags", {}).get("value", "").split(","))
		kinds = sorted(BIOMES.glob("*/Controls/*.hctl"))
		self.assertTrue(kinds, "no kinds of areas found")
		lost = [f"{file.parent.parent.name}/{file.stem}" for file in kinds if not known & set(json.loads(file.read_text(encoding="utf-8"))["defaultTags"])]
		self.assertEqual(lost, [], "no graph grows anything in these kinds of areas. A graph was probably overwritten with an older state")


if __name__ == "__main__":
	unittest.main()

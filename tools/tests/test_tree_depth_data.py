#!/usr/bin/env python3
# Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

"""Guards the trees of the continent (map 0) against being buried in the ground.

A tree keeps its height when the land under it is shaped anew. The generator sets the trees of its own piece
again, but not those of the neighbour whose land the piece raised: on 2026-12-30 two pieces of the Northwood buried
103 spruces and firs of the pieces next to them, up to 10.7 m deep.

Skips rather than fails when the data submodules are unavailable.

	python tools/tests/test_tree_depth_data.py
"""

import sys
import unittest
from functools import lru_cache
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from world_fixtures import requires_live_data  # noqa: E402

import numpy as np  # noqa: E402

from worldkit.constants import CELL_SIZE, PAGE_SIZE  # noqa: E402
from worldkit.formats.hfol import load_hfol  # noqa: E402
from worldkit.formats.hmsh import parse_hmsh  # noqa: E402
from worldkit.formats.tile import parse_tile  # noqa: E402
from worldkit.surface import sample  # noqa: E402

CLIENT = Path(__file__).resolve().parents[2] / "data" / "client"
WORLD = CLIENT / "Worlds" / "Development" / "Development"

# The big roots of the giants are set 1.15 m into the ground on purpose, and on a slope it reaches a little higher.
MAX_DEPTH = 1.5
MIN_HEIGHT = 2.5
WOOD = ("bark", "trunk", "wood", "branch")


@lru_cache(maxsize=None)
def is_tree(mesh):
	model = parse_hmsh(CLIENT / mesh)
	return model.bounds[1][1] > MIN_HEIGHT and any(word in part.material.lower() for part in model.submeshes for word in WOOD)


def buried(plants, outer, inner, west, north):
	"""(depth, plant) of every plant whose origin lies deeper than MAX_DEPTH below the ground of its page."""
	if not plants:
		return []
	position = np.array([plant.position for plant in plants])
	column = np.clip(((position[:, 0] - west) / CELL_SIZE).astype(int), 0, 127)
	row = np.clip(((position[:, 2] - north) / CELL_SIZE).astype(int), 0, 127)
	# The ground of a cell is nowhere higher than its highest vertex. Only what fails this gets measured exactly.
	highest = np.max([outer[row, column], outer[row, column + 1], outer[row + 1, column], outer[row + 1, column + 1], inner[row, column]], axis=0)
	found = []
	for k in np.flatnonzero(highest - position[:, 1] > MAX_DEPTH):
		depth = sample(outer, inner, position[k, 0] - west, position[k, 2] - north)[0] - position[k, 1]
		if depth > MAX_DEPTH:
			found.append((float(depth), plants[k]))
	return found


@requires_live_data
class TreeDepthTest(unittest.TestCase):
	def test_no_tree_is_buried(self):
		trees, wrong = 0, []
		for file in sorted((WORLD / "Foliage").glob("*.hfol")):
			x, z = divmod(int(file.stem), 256)
			plants = [plant for plant in load_hfol(file).instances if is_tree(plant.mesh)]
			trees += len(plants)
			if plants:
				page = parse_tile(WORLD / "Terrain" / f"{x}_{z}.tile")
				wrong += [(depth, f"{x}_{z}", plant) for depth, plant in buried(plants, page.outer, page.inner, (x - 32) * PAGE_SIZE, (z - 32) * PAGE_SIZE)]
		self.assertGreater(trees, 10000, "hardly any trees found, the test looks at the wrong plants")
		if wrong:
			worst = [f"  page {page}: {plant.mesh.split('/')[-1]} at {', '.join(f'{v:.1f}' for v in plant.position)}, {depth:.1f} m deep"
				for depth, page, plant in sorted(wrong, key=lambda entry: -entry[0])[:20]]
			self.fail(f"{len(wrong)} trees are buried deeper than {MAX_DEPTH} m. Set them on the ground again, in the plant page and in the record "
				"of the PCG instance that owns them (docs/falwyn-ring.md):\n" + "\n".join(worst))


if __name__ == "__main__":
	unittest.main()
